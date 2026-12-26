#ifndef PROBOOK_TOUCHPAD_H
#define PROBOOK_TOUCHPAD_H

// Turns precision touchpad reports into the frames of Haiku's touchpad
// protocol. Haiku's mouse add-on then does motion, tap, tap-drag and two
// finger scrolling. This class covers what r1beta6 lacks: the two finger tap,
// the right button area of a clickpad and jumps when the tracked finger changes.

#include "HIDCollection.h"
#include "HIDReport.h"
#include "HIDReportItem.h"
#include <usb/USB_hid.h>
#include <keyboard_mouse_driver.h>

namespace ProBookELAN {

class Touchpad {
    // Descriptors report 0..1. These give the add-on a fixed, 3:2 surface.
    static constexpr uint32 kWidth = 3000, kHeight = 2000;
    // Padding keeps every position out of the add-on's edge scroll zones,
    // which would otherwise steal pointer motion near the right and bottom.
    static constexpr uint32 kPadX = kWidth / 5, kPadY = kHeight / 5;
    static constexpr uint32 kLimit = 10;
    static constexpr bigtime_t kTapTime = 300000;
    static constexpr int32 kTapSlop = 90;

    struct Slot {
        HIDReportItem *tip, *id, *x, *y, *confidence;
    };
    struct Point {
        uint32 id;
        int32 x, y;
    };

    Slot fSlots[kLimit] = {};
    uint32 fSize = 0;
    HIDReportItem *fCount = nullptr, *fTime = nullptr, *fButton = nullptr;

    Point fFrame[kLimit] = {}, fStart[kLimit] = {};
    uint32 fDown = 0, fStarted = 0, fRemaining = 0, fScan = 0;
    bool fPressed = false, fPalm = false;

    uint32 fMost = 0, fTracked = 0, fButtons = 0;
    bool fTracking = false, fMoved = false, fClicked = false;
    bigtime_t fSince = 0;

    uint8 fTaps = 0;
    bool fReset = false;
    touchpad_movement fLater = {};

    static bool Extract(HIDReportItem* item)
    {
        return item->Extract() == B_OK && item->Valid();
    }

    static touchpad_movement Frame(uint32 buttons)
    {
        touchpad_movement out = {};
        out.buttons = buttons;
        // Zero means "two fingers" to the add-on, so always report a width.
        out.fingerWidth = 4;
        return out;
    }

    touchpad_movement Touch(uint32 buttons, const Point& point,
        uint8 fingers) const
    {
        touchpad_movement out = Frame(buttons);
        out.fingers = fingers;
        // After a click, a feather touch: the add-on starts no tap below this,
        // and would otherwise add one when the finger leaves the clickpad.
#ifdef PROBOOK_NATIVE_TAPS
        // This add-on cannot cancel a tap after a contact loses confidence.
        // Let motion through now and arm its tap only after a valid lift.
        out.zPressure = 1;
#else
        out.zPressure = fClicked ? 1 : 50;
#endif
        out.xPosition = 1 + point.x;
        // The add-on expects y to grow away from the user.
        out.yPosition = 1 + kPadY + (kHeight - point.y);
        return out;
    }

    const Point* Find(uint32 id) const
    {
        for (uint32 i = 0; i < fDown; ++i) {
            if (fFrame[i].id == id)
                return &fFrame[i];
        }
        return nullptr;
    }

    // While a button is held, the finger furthest from the user drags.
    const Point& Highest() const
    {
        uint32 best = 0;
        for (uint32 i = 1; i < fDown; ++i) {
            if (fFrame[i].y < fFrame[best].y)
                best = i;
        }
        return fFrame[best];
    }

    void Track()
    {
        if (fDown && !fMost) {
            fStarted = 0;
            fMoved = false;
            fClicked = fButtons != 0;
        }
        for (uint32 i = 0; i < fDown; ++i) {
            const Point& point = fFrame[i];
            uint32 n = 0;
            while (n < fStarted && fStart[n].id != point.id)
                ++n;
            if (n == fStarted) {
                if (fStarted < kLimit)
                    fStart[fStarted++] = point;
                continue;
            }
            const int32 dx = point.x - fStart[n].x, dy = point.y - fStart[n].y;
            if (dx > kTapSlop || dx < -kTapSlop || dy > kTapSlop || dy < -kTapSlop)
                fMoved = true;
        }
        if (fDown > fMost)
            fMost = fDown;
    }

    bool Gesture(touchpad_movement& out, bigtime_t now)
    {
        if (fDown && !fMost)
            fSince = now;
        Track();

        // Choose the button once, when the pad is pressed.
        if (fPressed && !fButtons) {
            fClicked = true;
            fButtons = 1;
            if (fDown == 2)
                fButtons = 2;
            else if (fDown >= 3)
                fButtons = 4;
            else if (fDown == 1 && fFrame[0].x > int32(kWidth / 2)
                    && fFrame[0].y > int32(kHeight * 3 / 4))
                fButtons = 2;
        } else if (!fPressed) {
            fButtons = 0;
        }

        const Point* point = nullptr;
        uint8 fingers = 1;
        if (fDown && fButtons) {
            point = &Highest();
        } else if (fDown && fMost < 2) {
            point = &fFrame[0];
        } else if (fDown == 2) {
            point = fTracking ? Find(fTracked) : nullptr;
            if (!point)
                point = &fFrame[0];
            fingers = 3;
        }

        if (point && fTracking && point->id != fTracked) {
            // Restart motion tracking instead of jumping between fingers.
            fLater = Touch(fButtons, *point, fingers);
            fReset = true;
            fTracked = point->id;
            out = Frame(fButtons);
            return true;
        }
        if (point) {
            fTracked = point->id;
            fTracking = true;
            out = Touch(fButtons, *point, fingers);
            return true;
        }

        fTracking = false;
        if (!fDown) {
            const bool tap = fMost && fMost == fStarted && !fMoved && !fClicked
                && !fPalm && now - fSince <= kTapTime;
#ifdef PROBOOK_NATIVE_TAPS
            // Keep the user's tap sensitivity and tap-drag settings in the
            // add-on. A short touch followed by a lift has no pointer delta.
            if (tap && fMost <= 2) {
                fLater = Touch(0, fStart[0], fMost == 2 ? 3 : 1);
                fLater.zPressure = 50;
                fReset = true;
                fTaps = 1;
            }
#else
            if (tap && fMost == 2)
                fTaps = 2;
#endif
            fMost = 0;
        }
        out = Frame(fButtons);
#ifndef PROBOOK_NATIVE_TAPS
        // On r1beta6, a zero-pressure two-finger mask clears a possible
        // tap in the add-on when the firmware reclassifies a palm.
        if (!fDown && fPalm && !fButtons)
            out.fingers = 3;
#endif
        return true;
    }

public:
    bool Init(HIDCollection& collection, HIDReport& report)
    {
        const uint32 n = collection.CountChildrenFlat(COLLECTION_LOGICAL);
        for (uint32 i = 0; i < n && fSize < kLimit; ++i) {
            HIDCollection* child = collection.ChildAtFlat(COLLECTION_LOGICAL, i);
            if (!child || child->UsagePage() != B_HID_USAGE_PAGE_DIGITIZER
                    || child->UsageID() != B_HID_UID_DIG_FINGER)
                continue;
            Slot slot = {};
            const uint32 items = child->CountItemsFlat();
            for (uint32 j = 0; j < items; ++j) {
                HIDReportItem* item = child->ItemAtFlat(j);
                if (!item || item->Report() != &report || !item->HasData())
                    continue;
                if (item->UsagePage() == B_HID_USAGE_PAGE_DIGITIZER) {
                    if (item->UsageID() == B_HID_UID_DIG_TIP_SWITCH && !slot.tip)
                        slot.tip = item;
                    if (item->UsageID() == B_HID_UID_DIG_CONTACT_IDENTIFIER && !slot.id)
                        slot.id = item;
                    if (item->UsageID() == B_HID_UID_DIG_TOUCH_VALID && !slot.confidence)
                        slot.confidence = item;
                } else if (item->UsagePage() == B_HID_USAGE_PAGE_GENERIC_DESKTOP
                        && !item->Relative()) {
                    if (item->UsageID() == B_HID_UID_GD_X && !slot.x)
                        slot.x = item;
                    if (item->UsageID() == B_HID_UID_GD_Y && !slot.y)
                        slot.y = item;
                }
            }
            if (slot.tip && slot.id && slot.x && slot.y)
                fSlots[fSize++] = slot;
        }
        fCount = report.FindItem(B_HID_USAGE_PAGE_DIGITIZER, B_HID_UID_DIG_CONTACT_COUNT);
        fTime = report.FindItem(B_HID_USAGE_PAGE_DIGITIZER, B_HID_UID_DIG_SCAN_TIME);
        fButton = report.FindItem(B_HID_USAGE_PAGE_BUTTON, 1);
        return fSize && fCount;
    }

    static touchpad_specs Specs()
    {
        touchpad_specs specs = {};
        specs.areaStartX = 0;
        specs.areaEndX = kWidth + kPadX;
        specs.areaStartY = 0;
        specs.areaEndY = kHeight + 2 * kPadY;
        specs.width = specs.areaEndX;
        specs.minPressure = 1;
        specs.realMaxPressure = 100;
        specs.maxPressure = 255;
        return specs;
    }

    // Frames owed from earlier reports. Drain them before reading a new one.
    bool pending = false;

    bool Next(touchpad_movement& out)
    {
        if (fReset) {
            out = fLater;
            fReset = false;
        } else if (fTaps) {
            out = Frame(fTaps == 2 ? 2 : 0);
            --fTaps;
        } else {
            pending = false;
            return false;
        }
        pending = fReset || fTaps;
        return true;
    }

    // Consume the current report. False until a whole frame has arrived.
    bool Read(touchpad_movement& out, bigtime_t now)
    {
        if (!Extract(fCount) || (fTime && !Extract(fTime))) {
            fRemaining = 0;
            return false;
        }
        const uint32 count = fCount->Data();
        const uint32 time = fTime ? fTime->Data() : 0;
        // A positive count starts a frame. Hybrid continuations have count zero.
        if (count || !fRemaining) {
            fRemaining = 0;
            if (count > kLimit || (fButton && !Extract(fButton)))
                return false;
            fRemaining = count;
            fScan = time;
            fDown = 0;
            fPalm = false;
            // Hybrid continuations may have the button field cleared.
            fPressed = fButton && (fButton->Data() & 1);
        } else if (time != fScan) {
            fRemaining = 0;
            return false;
        }
        for (uint32 i = 0; i < fSize && fRemaining; ++i, --fRemaining) {
            const Slot& slot = fSlots[i];
            if (!Extract(slot.tip) || !Extract(slot.id)) {
                fRemaining = 0;
                return false;
            }
            if (!(slot.tip->Data() & 1))
                continue;
            // Invalid contacts cannot act as a lift or a second finger.
            if ((slot.confidence && !Extract(slot.confidence))
                    || !Extract(slot.x) || !Extract(slot.y) || Find(slot.id->Data())) {
                fRemaining = 0;
                return false;
            }
            if (slot.confidence && !slot.confidence->Data()) {
                fPalm = true;
                continue;
            }
            fFrame[fDown++] = {slot.id->Data(),
                int32(slot.x->ScaledFloatData() * kWidth),
                int32(slot.y->ScaledFloatData() * kHeight)};
        }
        if (fRemaining)
            return false;
        const bool produced = Gesture(out, now);
        pending = fReset || fTaps;
        return produced;
    }
};

} // namespace ProBookELAN
#endif
