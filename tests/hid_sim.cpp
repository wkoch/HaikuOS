// Synthetic I2C HID descriptors and reports, decoded by Haiku's own parser.
#include <cassert>
#include <cstdio>
#include <vector>
#include "ProBookContacts.h"

struct Finger {
    uint8 tip, id;
    uint16 x, y;
};

struct Screen {
    HIDParser parser{nullptr};
    HIDReport* report;
    HIDReportItem* first;
    ProBookELAN::Queue queue;
    ProBookELAN::Contacts touch;
    unsigned slots;
    bool flat;

    explicit Screen(unsigned n, bool simple = false) : slots(n), flat(simple)
    {
        std::vector<uint8> d = {5,13,9,4,0xa1,1,0x85,2}; // Touch Screen, report 2
        for (unsigned i = 0; i < slots; ++i) {
            if (!flat)
                d.insert(d.end(), {5,13,9,0x22,0xa1,2}); // Finger, logical
            d.insert(d.end(), {
                9,0x42,0x15,0,0x25,1,0x75,1,0x95,1,0x81,2, // Tip Switch
                0x75,7,0x81,3,                                // padding
                9,0x51,0x25,127,0x75,8,0x81,2,               // Contact ID
                5,1,9,0x30,9,0x31,0x26,255,15,0x75,16,0x95,2,0x81,2 // X/Y
            });
            if (!flat)
                d.push_back(0xc0);
        }
        if (!flat)
            d.insert(d.end(), {5,13,9,0x54,9,0x56,0x25,127,0x75,8,0x95,2,0x81,2});
        d.push_back(0xc0);
        assert(parser.ParseReportDescriptor(d.data(), d.size()) == B_OK);
        report = parser.FindReport(HID_REPORT_TYPE_INPUT, 2);
        assert(report && queue.Init(report->ReportSize()));
        auto* collection = parser.RootCollection()->ChildAtFlat(COLLECTION_APPLICATION, 0);
        first = report->FindItem(13, 0x42);
        assert(collection && first);
        touch.Init(*collection, *report, first, *report->FindItem(1, 0x30),
            *report->FindItem(1, 0x31));
        assert(touch.Size() == slots);
    }

    tablet_movement event = {};
    unsigned hovers = 0;
    bool Move()
    {
        bool prior = touch.pressed;
        if (!touch.Movement(event, 12345))
            return false;
        // A press somewhere new arrives as a button-less move, then the press.
        if (!prior && touch.pressed && !event.buttons) {
            assert(event.has_contact && !event.clicks && !event.pressure);
            assert(touch.pending && event.xpos == touch.x && event.ypos == touch.y);
            const float px = event.xpos, py = event.ypos;
            prior = false;
            ++hovers;
            assert(touch.Movement(event, 12345));
            assert(event.buttons == 1 && event.xpos == px && event.ypos == py);
        }
        assert(event.has_contact && event.timestamp == 12345 && !event.switches);
        assert(event.buttons == touch.pressed && event.pressure == touch.pressed);
        assert(event.clicks == (!prior && touch.pressed));
        assert(event.xpos == touch.x && event.ypos == touch.y);
        return true;
    }

    bool Feed(uint8 count, Finger a, Finger b = {}, uint8 scan = 0)
    {
        assert(!touch.pending);
        std::vector<uint8> packet = {0, 0, 2};
        auto append = [&](Finger f) {
            packet.insert(packet.end(), {f.tip, f.id, uint8(f.x), uint8(f.x >> 8),
                uint8(f.y), uint8(f.y >> 8)});
        };
        append(a);
        if (slots > 1)
            append(b);
        if (!flat)
            packet.insert(packet.end(), {count, scan});
        packet[0] = packet.size();
        uint8 id;
        const uint8* payload;
        size_t length;
        assert(ProBookELAN::Decode(packet.data(), packet.size(), parser.UsesReportIDs(),
            id, payload, length) == ProBookELAN::Result::Data);
        assert(id == report->ID() && length == report->ReportSize());
        bool dropped;
        assert(queue.Push(payload, length, dropped) && !dropped);
        report->SetReport(B_OK, queue.Pop(), length);
        return Move();
    }
};

// For each of nine targets, the new touch may precede or follow the old
// lift. Check all 2^9 orders with both parallel and split reports.
static void Sweep(unsigned slots)
{
    Screen s(slots);
    for (unsigned order = 0; order < 512; ++order) {
        Finger previous = {};
        for (uint8 i = 0; i < 9; ++i) {
            Finger next{1, uint8(i+1), uint16(500 + 1500*(i%3)), uint16(500 + 1500*(i/3))};
            const bool second = (order & (1u << i)) != 0;
            Finger first = second ? previous : next;
            Finger last = second ? next : previous;
            if (slots == 1) {
                assert(!s.Feed(2, first));
                assert(s.Feed(0, last));
            } else {
                assert(s.Feed(2, first, last));
            }
            if (i) {
                assert(!s.event.buttons && !s.event.clicks);
                assert(s.event.xpos == previous.x / 4095.f);
                assert(s.event.ypos == previous.y / 4095.f);
                assert(s.touch.pending && s.Move());
            }
            assert(s.event.buttons == 1 && s.event.clicks == 1);
            assert(s.event.xpos == next.x / 4095.f && s.event.ypos == next.y / 4095.f);
            assert(s.touch.OtherSlot() == second);
            previous = next;
            previous.tip = 0;
        }
        assert(s.Feed(1, previous) && !s.event.buttons && !s.touch.pending);
    }
}

static void CheckQueueRotation()
{
    ProBookELAN::Queue q;
    uint8_t packet[64] = {};
    assert(q.Init(sizeof(packet)));
    uint8_t* active = nullptr;
    for (unsigned cycle = 0; cycle < 512; ++cycle) {
        for (unsigned n = 0; n < 16; ++n) {
            bool dropped;
            memset(packet, (cycle + n) & 255, sizeof(packet));
            assert(q.Push(packet, sizeof(packet), dropped) && dropped == (n >= 8));
            if (active)
                assert(active[0] == uint8_t(cycle + 14));
        }
        for (unsigned n = 8; n < 16; ++n) {
            uint8_t* next = q.Pop();
            assert(next && next != active);
            for (size_t i = 0; i < sizeof(packet); ++i)
                assert(next[i] == uint8_t(cycle + n));
            for (size_t i = 0; i < 3; ++i)
                assert(next[sizeof(packet) + i] == 0);
            active = next;
        }
        assert(!q.Pop());
    }
}

int main()
{
    CheckQueueRotation();
    const Finger a{1, 17, 4095, 0}, b{1, 38, 0, 4095}, up{0, 17, 0, 0};
    Screen parallel(2);
    auto& t = parallel.touch;
    assert(parallel.Feed(2, up, b) && t.pressed && t.OtherSlot());
    assert(parallel.first->Extract() == B_OK && !parallel.first->Data());
    assert(t.x == 0 && t.y == 1);
    assert(parallel.Feed(2, b, a) && t.x == 0 && t.y == 1);
    assert(parallel.Feed(2, a, b) && t.x == 0 && t.y == 1);
    assert(parallel.Feed(2, a, {0,38,0,0}) && !t.pressed && t.y == 1);
    assert(!t.pending && !parallel.Feed(1, a)); // second finger still down
    assert(!parallel.Feed(1, up, b)); // ignore stale slot beyond count
    assert(parallel.Feed(1, a) && t.pressed && t.x == 1);
    assert(!parallel.Feed(1, {1,17,5000,0}) && t.pressed && t.x == 1);
    assert(parallel.Feed(2, up, b) && !t.pressed && t.x == 1);
    assert(t.pending && parallel.Move() && t.pressed && t.y == 1 && !t.pending);
    assert(parallel.Feed(0, a, b) && !t.pressed);
    assert(!parallel.Feed(0, a, b));
    assert(!parallel.Feed(17, a, b) && !t.pressed);

    Screen hybrid(1);
    auto& h = hybrid.touch;
    assert(!hybrid.Feed(2, up) && !h.pressed);
    assert(hybrid.Feed(0, b) && h.pressed && h.y == 1);
    assert(!hybrid.Feed(2, a) && h.pressed);
    assert(hybrid.Feed(0, b) && h.pressed && h.y == 1);
    assert(!hybrid.Feed(2, up, {}, 1));
    assert(!hybrid.Feed(0, up, {}, 2) && h.pressed); // mismatched scan time
    assert(!hybrid.Feed(2, a));
    assert(hybrid.Feed(1, {0,38,0,0}) && !h.pressed); // restart interrupted frame

    Screen flat(1, true);
    assert(flat.Feed(1, b) && flat.touch.pressed && flat.touch.y == 1);
    assert(flat.Feed(1, up) && !flat.touch.pressed && flat.touch.y == 1);
    for (unsigned slots : {1u,2u}) {
        Screen lost(slots);
        // No lift in the input stream between two distinct contact IDs.
        assert(lost.Feed(1,a));
        assert(lost.Feed(1,b) && !lost.event.buttons && lost.event.xpos == 1);
        assert(lost.touch.pending && lost.Move());
        assert(lost.event.clicks == 1 && lost.event.buttons == 1 && lost.event.ypos == 1);
        assert(lost.Feed(1,b) && !lost.touch.pending && !lost.event.clicks);
        assert(lost.Feed(0,up) && !lost.event.buttons && !lost.touch.pending);
    }
    Screen drag(2);
    assert(drag.Feed(1,a) && drag.Feed(2,a,b));
    assert(drag.Feed(1,b) && !drag.event.buttons && !drag.touch.pending);
    assert(!drag.Feed(1,b)); // The remaining finger was already held.
    assert(!drag.Feed(0,up) && drag.Feed(1,b));
    // A held contact survives a drag, then its lift shares the next tap.
    for (unsigned slots : {1u, 2u}) {
        for (bool reversed : {false, true}) {
            Screen s(slots);
            const Finger lift{0,38,0,0}, next{1,55,1400,700};
            auto pair = [&](Finger first, Finger second) {
                if (slots == 2)
                    return s.Feed(2, first, second);
                assert(!s.Feed(2, first));
                return s.Feed(0, second);
            };
            assert(s.Feed(1,a) && pair(a,b));
            assert(s.Feed(1,b) && !s.event.buttons && !s.touch.pending);
            assert(!s.Feed(1,b) && !pair(up,b));
            assert(pair(reversed ? next : lift, reversed ? lift : next));
            assert(s.event.clicks == 1 && s.event.xpos == 1400/4095.f);
            assert(s.Feed(1,next) && !s.event.clicks);
            assert(s.Feed(0,up) && !s.event.buttons);
        }
    }
    Screen tap(1, true);
    assert(tap.Feed(1,a) && tap.hovers == 1);
    assert(tap.Feed(0,up));
    // Tapping the same spot again needs no extra move.
    assert(tap.Feed(1,a) && tap.hovers == 1 && tap.event.clicks == 1);
    assert(tap.Feed(0,up));
    assert(tap.Feed(1,b) && tap.hovers == 2);

    Sweep(1);
    Sweep(2);
    puts("1024 sequences of nine touches and releases OK");
    puts("Haiku HID: parallel, hybrid, flat and successive contacts OK");
}
