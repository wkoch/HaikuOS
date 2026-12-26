// A precision touchpad descriptor, decoded by Haiku's HID parser, converted by
// ProBookTouchpad.h and interpreted by Haiku's own TouchpadMovement.
#include <cassert>
#include <cstdio>
#include <cstdarg>
#include <cstdlib>
#include <vector>
#include <OS.h>
#include "ProBookPackets.h"
#include "ProBookTouchpad.h"
#include "movement_maker.h"

bigtime_t gNow = 1000000;
extern "C" void debug_printf(const char*, ...) {}

struct Finger {
    uint8 id;
    int x, y; // fractions of the pad in thousandths
};

struct Totals {
    int x = 0, y = 0, wheelX = 0, wheelY = 0;
    std::vector<uint32> presses;
    uint32 held = 0;
};

struct Pad {
    HIDParser parser{nullptr};
    HIDReport* report;
    ProBookELAN::Queue queue;
    ProBookELAN::Touchpad pad;
    TouchpadMovement maker;
    touchpad_movement last = {};
    Totals total;
    unsigned slots;

    explicit Pad(unsigned n) : slots(n)
    {
        std::vector<uint8> d = {5,13,9,5,0xa1,1,0x85,4}; // Touch Pad, report 4
        for (unsigned i = 0; i < slots; ++i) {
            d.insert(d.end(), {
                5,13,9,0x22,0xa1,2,                         // Finger, logical
                9,0x47,9,0x42,0x15,0,0x25,1,0x75,1,0x95,2,0x81,2, // confidence, tip
                0x75,6,0x95,1,0x81,3,
                9,0x51,0x25,127,0x75,8,0x81,2,              // Contact ID
                5,1,0x26,0xe8,3,0x75,16,9,0x30,9,0x31,0x95,2,0x81,2, // X/Y 0..1000
                0xc0});
        }
        d.insert(d.end(), {
            5,13,9,0x56,0x27,0xff,0xff,0,0,0x75,16,0x95,1,0x81,2, // Scan Time
            9,0x54,0x25,127,0x75,8,0x81,2,                         // Contact Count
            5,9,9,1,0x25,1,0x75,1,0x81,2,0x75,7,0x81,3,            // Button 1
            0xc0});
        assert(parser.ParseReportDescriptor(d.data(), d.size()) == B_OK);
        report = parser.FindReport(HID_REPORT_TYPE_INPUT, 4);
        assert(report && queue.Init(report->ReportSize()));
        auto* collection = parser.RootCollection()->ChildAtFlat(COLLECTION_APPLICATION, 0);
        assert(collection && pad.Init(*collection, *report));
        maker.SetSettings(kDefaultTouchpadSettings);
        maker.SetSpecs(ProBookELAN::Touchpad::Specs());
        maker.click_speed = 500000;
    }

    void Apply(const touchpad_movement& frame)
    {
        mouse_movement out;
        bigtime_t timeout;
        assert(maker.EventToMovement(&frame, &out, timeout) == B_OK);
        total.x += out.xdelta;
        total.y += out.ydelta;
        total.wheelX += out.wheel_xdelta;
        total.wheelY += out.wheel_ydelta;
        if (out.buttons & ~total.held)
            total.presses.push_back(out.buttons & ~total.held);
        total.held = out.buttons;
        last = frame;
    }

    // One report of up to `slots` fingers. count < 0 continues a hybrid frame.
    bool Report(const std::vector<Finger>& fingers, bool button, int count,
        bool confident = true)
    {
        std::vector<uint8> p = {0, 0, 4};
        for (unsigned i = 0; i < slots; ++i) {
            const bool used = i < fingers.size();
            const Finger f = used ? fingers[i] : Finger{0, 0, 0};
            p.insert(p.end(), {uint8(used ? (confident ? 3 : 2) : 0), f.id,
                uint8(f.x), uint8(f.x >> 8), uint8(f.y), uint8(f.y >> 8)});
        }
        const uint16 scan = gNow / 100;
        p.insert(p.end(), {uint8(scan), uint8(scan >> 8), uint8(count < 0 ? 0 : count), uint8(button)});
        p[0] = p.size();
        uint8 id;
        const uint8* payload;
        size_t length;
        assert(ProBookELAN::Decode(p.data(), p.size(), parser.UsesReportIDs(),
            id, payload, length) == ProBookELAN::Result::Data);
        bool dropped;
        assert(queue.Push(payload, length, dropped) && !dropped);
        report->SetReport(B_OK, queue.Pop(), length);
        touchpad_movement frame;
        const bool emitted = pad.Read(frame, gNow);
        if (emitted)
            Apply(frame);
        while (pad.pending && pad.Next(frame))
            Apply(frame);
        return emitted;
    }

    void Frame(const std::vector<Finger>& fingers, bool button = false)
    {
        gNow += 8000;
        // A lift is reported as one contact without its tip.
        if (fingers.empty()) {
            Report({}, button, 1);
            return;
        }
        for (size_t at = 0; at < fingers.size(); at += slots) {
            std::vector<Finger> part(fingers.begin() + at,
                fingers.begin() + std::min(at + slots, fingers.size()));
            Report(part, button, at ? -1 : int(fingers.size()));
        }
    }

    // Lift everything and let the add-on's tap timers expire.
    void Lift()
    {
        Frame({});
        for (int i = 0; i < 12; ++i) {
            gNow += 50000;
            Apply(last);
        }
        assert(!total.held);
    }

    Totals Take()
    {
        Lift();
        gNow += 1000000;
        Totals result = total;
        total = Totals();
        return result;
    }

    // Move every finger by (dx, dy) per frame.
    Totals Drag(std::vector<Finger> fingers, int dx, int dy, bool button = false)
    {
        for (int i = 0; i < 30; ++i) {
            Frame(fingers, button);
            for (Finger& f : fingers) {
                f.x += dx;
                f.y += dy;
            }
        }
        return Take();
    }

    Totals Tap(std::vector<Finger> fingers)
    {
        Frame(fingers);
        Frame(fingers);
        return Take();
    }
};

int main()
{
    for (unsigned slots : {1u, 5u}) {
        Pad p(slots);
        Totals t = p.Drag({{1, 300, 300}}, 8, 0);
        assert(t.x > 0 && !t.y && !t.wheelX && !t.wheelY && t.presses.empty());
        // Away from the user is up, which Haiku counts as positive.
        t = p.Drag({{1, 300, 600}}, 0, -8);
        assert(!t.x && t.y > 0 && t.presses.empty());
        // The right and bottom edges move the pointer; they do not scroll.
        t = p.Drag({{1, 990, 700}}, 0, -8);
        assert(t.y > 0 && !t.wheelY);
        t = p.Drag({{1, 300, 990}}, 8, 0);
        assert(t.x > 0 && !t.wheelX);

        t = p.Drag({{1, 300, 300}, {2, 500, 300}}, 0, 8);
        assert(!t.x && !t.y && t.wheelY && !t.wheelX && t.presses.empty());
        const int down = t.wheelY;
        t = p.Drag({{3, 300, 600}, {4, 500, 600}}, 0, -8);
        assert(!t.y && t.wheelY && (t.wheelY > 0) != (down > 0));
        t = p.Drag({{3, 300, 500}, {4, 500, 500}}, 8, 0);
        assert(!t.x && t.wheelX && t.presses.empty());

        t = p.Tap({{5, 400, 400}});
        assert(t.presses == std::vector<uint32>{1});
        t = p.Tap({{5, 400, 400}, {6, 600, 400}});
        assert(t.presses == std::vector<uint32>{2});
        // Fingers rarely land or leave in the same report.
        p.Frame({{7, 400, 400}});
        p.Frame({{7, 400, 400}, {8, 600, 400}});
        p.Frame({{8, 600, 400}});
        t = p.Take();
        assert(t.presses == std::vector<uint32>{2} && !t.x && !t.y);
        // Held too long is not a tap.
        for (int i = 0; i < 60; ++i)
            p.Frame({{5, 400, 400}, {6, 600, 400}});
        assert(p.Take().presses.empty());

        p.Frame({{9, 200, 500}}, true);
        assert(p.Take().presses == std::vector<uint32>{1});
        p.Frame({{9, 800, 900}}, true);
        assert(p.Take().presses == std::vector<uint32>{2});
        p.Frame({{9, 200, 500}, {10, 500, 500}}, true);
        assert(p.Take().presses == std::vector<uint32>{2});

        // Thumb holds the clickpad while a second finger drags.
        p.Frame({{11, 300, 900}}, true);
        std::vector<Finger> two = {{11, 300, 900}, {12, 400, 400}};
        for (int i = 0; i < 30; ++i, two[1].x += 8)
            p.Frame(two, true);
        assert(p.total.held == 1 && p.total.x > 0 && !p.total.wheelX);
        t = p.Take();
        assert(t.presses == std::vector<uint32>{1});

        // Lifting one scrolling finger must not move or click.
        std::vector<Finger> scroll = {{13, 300, 300}, {14, 500, 300}};
        for (int i = 0; i < 20; ++i, scroll[0].y += 8, scroll[1].y += 8)
            p.Frame(scroll);
        p.total.x = p.total.y = 0;
        for (int i = 0; i < 20; ++i)
            p.Frame({{14, 500 + i * 8, 460}});
        t = p.Take();
        assert(!t.x && !t.y && t.presses.empty());
    }

    // A new frame with an impossible count must discard the incomplete one.
    Pad hybrid(1);
    assert(!hybrid.Report({{1, 200, 300}}, false, 2));
    assert(!hybrid.Report({{2, 400, 500}}, false, 11));
    assert(hybrid.Report({{3, 600, 700}}, false, 0));
    assert(hybrid.last.fingers == 0 && !hybrid.last.buttons);
    assert(!hybrid.Report({{1, 200, 300}}, false, 2));
    gNow += 8000;
    assert(!hybrid.Report({{2, 400, 500}}, false, 0));
    assert(!hybrid.Report({{1, 200, 300}}, true, 2));
    assert(hybrid.Report({{2, 400, 500}}, false, 0));
    assert(hybrid.last.buttons == 2 && hybrid.Take().presses == std::vector<uint32>{2});

    for (unsigned slots : {1u, 5u}) {
        Pad p(slots);
        // Invalid coordinates must not masquerade as a finger lift.
        p.Frame({{1, 200, 300}}, true);
        assert(!p.Report({{1, 1001, 300}}, false, 1));
        assert(p.total.held == 1);
        p.Frame({{1, 210, 300}}, true);
        assert(p.Take().presses == std::vector<uint32>{1});

        // A single contact classified as a palm mid-gesture cancels the tap.
        p.Frame({{1, 200, 300}});
        assert(p.Report({{1, 200, 300}}, false, 1, false));
        assert(p.Take().presses.empty());

        // Three distinct IDs across a two-finger gesture cannot be a tap.
        p.Frame({{1, 200, 300}, {2, 400, 300}});
        p.Frame({{2, 400, 300}, {3, 600, 300}});
        assert(p.Take().presses.empty());

        // Reusing an ID within one report cannot create a second finger.
        p.Frame({{1, 200, 300}, {1, 400, 300}});
        assert(p.Take().presses.empty());

        // A physical click can precede the first contact in the same drag.
        p.Frame({}, true);
        p.Frame({{1, 300, 200}}, true);
        assert(p.last.zPressure == 1);
        p.Frame({{1, 300, 200}});
        assert(p.Take().presses == std::vector<uint32>{1});

        // A held mechanical button retains its mapping across zone changes.
        p.Frame({{1, 800, 900}}, true);
        p.Frame({{1, 300, 200}}, true);
        assert(p.total.held == 2 && p.Take().presses == std::vector<uint32>{2});
    }

    // Let the add-on handle tap-drag, double clicks and user preferences.
    for (unsigned slots : {1u, 5u}) {
        Pad p(slots);
        const std::vector<Finger> one = {{1, 300, 300}};
        p.Frame(one);
        p.Frame({});
        p.Frame(one);
        p.Frame({});
        assert(p.Take().presses == std::vector<uint32>({1, 1}));

        p.Frame(one);
        p.Frame({});
        p.Frame(one);
        assert(p.total.held == 1);
        p.Frame({{1, 350, 300}});
        p.Frame({{1, 400, 300}});
        assert(p.total.held == 1 && p.total.x > 0);
        assert(p.Take().presses == std::vector<uint32>{1});

        touchpad_settings disabled = kDefaultTouchpadSettings;
        disabled.tapgesture_sensibility = 0;
        p.maker.SetSettings(disabled);
        assert(p.Tap(one).presses.empty());
#ifdef PROBOOK_NATIVE_TAPS
        assert(p.Tap({{1, 300, 300}, {2, 500, 300}}).presses.empty());
#endif
        p.Frame(one, true);
        assert(p.Take().presses == std::vector<uint32>{1});
    }

    // Palms carry no confidence.
    Pad palm(5);
    for (int i = 0; i < 30; ++i) {
        gNow += 8000;
        palm.Report({{1, 100 + i * 8, 300}}, false, 1, false);
    }
    Totals t = palm.Take();
    assert(!t.x && !t.y && t.presses.empty());
    puts("Precision touchpad: motion, scroll, taps and clickpad through Haiku gestures OK");
}
