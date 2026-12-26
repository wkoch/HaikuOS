#ifndef PROBOOK_CONTACTS_H
#define PROBOOK_CONTACTS_H

#include "HIDCollection.h"
#include "HIDReport.h"
#include "HIDReportItem.h"
#include "ProBookPointer.h"
#include <usb/USB_hid.h>
#include <keyboard_mouse_driver.h>

namespace ProBookELAN {

// Bind once at attach time. No allocation or descriptor walks during input.
class Contacts : public Touch {
    struct Slot {
        HIDReportItem *tip, *id, *x, *y;
    };
    struct Point {
        uint32 id, index;
        float x, y;
    };
    static constexpr uint32 kLimit = 16;
    Slot fSlots[kLimit] = {};
    uint32 fSize = 0;
    HIDReportItem *fCount = nullptr, *fTime = nullptr;
    uint32 fActive = 0;
    bool fBlocked = false, fMultiple = false;
    bool fBlockedKnown = false;
    uint32 fBlockedID = 0;

    struct Frame {
        uint32 remaining, index, time, down;
        bool activeDown, activeUp, blockedUp, valid;
        Point point;
    } fFrame = {};
    // Position of the last delivered movement, and a press held back by one.
    float fSentX = -1, fSentY = -1;
    bool fDeferred = false, fLater = false;

    static bool Extract(HIDReportItem* item)
    {
        return item->Extract() == B_OK && item->Valid();
    }

    static Slot Bind(HIDCollection& finger, HIDReport& report)
    {
        Slot slot = {};
        const uint32 n = finger.CountItemsFlat();
        for (uint32 i = 0; i < n; ++i) {
            HIDReportItem* item = finger.ItemAtFlat(i);
            if (!item || item->Report() != &report || !item->HasData())
                continue;
            if (item->UsagePage() == B_HID_USAGE_PAGE_DIGITIZER) {
                if (item->UsageID() == B_HID_UID_DIG_TIP_SWITCH && !slot.tip)
                    slot.tip = item;
                if (item->UsageID() == B_HID_UID_DIG_CONTACT_IDENTIFIER && !slot.id)
                    slot.id = item;
            } else if (item->UsagePage() == B_HID_USAGE_PAGE_GENERIC_DESKTOP
                    && !item->Relative()) {
                // Some descriptors also give the center of the contact area.
                if (item->UsageID() == B_HID_UID_GD_X && !slot.x)
                    slot.x = item;
                if (item->UsageID() == B_HID_UID_GD_Y && !slot.y)
                    slot.y = item;
            }
        }
        return slot;
    }

    bool Collect(const Slot& slot)
    {
        if (!Extract(slot.tip) || (slot.id && !Extract(slot.id)))
            return false;
        const uint32 id = slot.id ? slot.id->Data() : fFrame.index;
        const bool active = pressed && id == fActive;
        if (!(slot.tip->Data() & 1)) {
            if (active)
                fFrame.activeUp = true;
            if (fBlockedKnown && slot.id && id == fBlockedID)
                fFrame.blockedUp = true;
            return true;
        }
        ++fFrame.down;
        if (active)
            fFrame.activeDown = true;
        if ((fFrame.valid && !active) || !Extract(slot.x) || !Extract(slot.y))
            return true;
        fFrame.point = {id, fFrame.index, slot.x->ScaledFloatData(), slot.y->ScaledFloatData()};
        fFrame.valid = true;
        return true;
    }

    bool Select()
    {
        const Point& point = fFrame.point;
        if (!fFrame.valid || !Update(true, true, point.x, point.y))
            return false;
        fActive = point.id;
        return true;
    }

public:
    void Init(HIDCollection& collection, HIDReport& report, HIDReportItem* tip,
        HIDReportItem& x, HIDReportItem& y)
    {
        const uint32 n = collection.CountChildrenFlat(COLLECTION_LOGICAL);
        for (uint32 i = 0; i < n && fSize < kLimit; ++i) {
            HIDCollection* child = collection.ChildAtFlat(COLLECTION_LOGICAL, i);
            if (!child || child->UsagePage() != B_HID_USAGE_PAGE_DIGITIZER
                    || child->UsageID() != B_HID_UID_DIG_FINGER)
                continue;
            Slot slot = Bind(*child, report);
            if (slot.tip && slot.x && slot.y)
                fSlots[fSize++] = slot;
        }
        // Preserve the first-axis path for single-touch, flat descriptors.
        if (!fSize) {
            fSlots[fSize++] = {tip, nullptr, &x, &y};
            return;
        }
        fCount = report.FindItem(B_HID_USAGE_PAGE_DIGITIZER, B_HID_UID_DIG_CONTACT_COUNT);
        fTime = report.FindItem(B_HID_USAGE_PAGE_DIGITIZER, B_HID_UID_DIG_SCAN_TIME);
    }

    uint32 Size() const { return fSize; }
    bool OtherSlot() const { return fFrame.point.index != 0; }
    // WaitForReport checks this flag only after taking the report lock.
    bool pending = false;

    bool Movement(tablet_movement& info, bigtime_t now)
    {
        bool prior = pressed;
        const bool deferred = fDeferred;
        if (deferred) {
            fDeferred = false;
            pending = fLater;
            prior = false;
        } else if (!(pending ? Next() : Read()))
            return false;
        info = {};
        info.xpos = x;
        info.ypos = y;
        info.has_contact = true;
        info.buttons = pressed ? 1 : 0;
        info.pressure = pressed ? 1.0f : 0.0f;
        info.clicks = pressed && !prior ? 1 : 0;
        info.timestamp = now;
        // Haiku's tablet add-on posts the button before the motion, and
        // app_server takes the press position from the pointer. Move first,
        // or a tap selects from wherever the pointer was.
        if (info.clicks && !deferred && (x != fSentX || y != fSentY)) {
            info.buttons = 0;
            info.pressure = 0.0f;
            info.clicks = 0;
            fDeferred = true;
            fLater = pending;
            pending = true;
        }
        fSentX = x;
        fSentY = y;
        return true;
    }

private:

    bool Next()
    {
        if (!pending)
            return false;
        pending = false;
        return Select();
    }

    bool Read()
    {
        if ((fCount && !Extract(fCount)) || (fTime && !Extract(fTime))) {
            fFrame = {};
            return false;
        }
        const uint32 count = fCount ? fCount->Data() : fSize;
        const uint32 time = fTime ? fTime->Data() : 0;
        // A positive count starts a frame. Hybrid continuations have count zero.
        if (count || !fFrame.remaining) {
            fFrame = {};
            if (count > kLimit)
                return false;
            fFrame.remaining = count;
            fFrame.time = time;
        } else if (time != fFrame.time) {
            fFrame = {};
            return false;
        }
        for (uint32 i = 0; i < fSize && fFrame.remaining; ++i) {
            if (!Collect(fSlots[i])) {
                fFrame = {};
                return false;
            }
            ++fFrame.index;
            --fFrame.remaining;
        }
        if (fFrame.remaining)
            return false;

        const bool wasMultiple = fMultiple;
        fMultiple = fFrame.down > 1;
        // Suppress the finger that survived a two-finger drag, but do
        // not swallow the next tap if its DOWN shares the survivor's UP.
        // Require an explicit release and a distinct, tracked contact.
        if (fBlocked && fBlockedKnown && fCount && fFrame.blockedUp
            && fFrame.down == 1 && fFrame.valid && fFrame.point.id != fBlockedID
            && fSlots[fFrame.point.index % fSize].id)
            fBlocked = false;
        if (!fFrame.down)
            fBlocked = false;
        if (!fBlocked || fMultiple)
            fBlockedKnown = false;
        if (pressed) {
            if (fFrame.activeDown)
                return fFrame.point.id == fActive && Select();
            // An explicit lift and a new tap can share a frame. Deliver UP
            // first. Never turn a finger held during a drag into another tap.
            // A complete single-contact report with a distinct tracking ID
            // can also follow a lost lift. Only recover in counted reports,
            // never from stale slots or a transition out of multi-touch.
            const bool replaced = fCount && fFrame.index == 1
                && fFrame.point.id != fActive;
            pending = !wasMultiple && (fFrame.activeUp || replaced)
                && fFrame.down == 1 && fFrame.valid && fSlots[0].id;
            fBlocked = fFrame.down && !pending;
            if (fBlocked && fFrame.down == 1 && fFrame.valid
                && fSlots[fFrame.point.index % fSize].id) {
                fBlockedID = fFrame.point.id;
                fBlockedKnown = true;
            }
            return Update(false, false, 0, 0);
        }
        return !fBlocked && Select();
    }
};

} // namespace ProBookELAN
#endif
