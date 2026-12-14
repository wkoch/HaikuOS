#ifndef PROBOOK_POINTER_H
#define PROBOOK_POINTER_H

#include <stdint.h>

namespace ProBookELAN {

// Haiku's tablet input add-on ignores frames without has_contact, including
// finger-up frames. Forward exactly one release at the last valid position.
struct Touch {
    bool pressed = false;
    float x = 0, y = 0;

    bool Update(bool tip, bool valid, float newX, float newY)
    {
        if (tip) {
            if (!valid || !(newX >= 0 && newX <= 1 && newY >= 0 && newY <= 1))
                return false;
            x = newX;
            y = newY;
        } else if (!pressed) {
            return false;
        }
        pressed = tip;
        return true;
    }
};

// Click count belongs to the new button edge, not to motion or holds.
struct Buttons {
    uint32_t previous = 0, lastPress = 0;
    int64_t when = 0;
    int count = 0;

    int Update(uint32_t buttons, int64_t now, int64_t speed)
    {
        const uint32_t pressed = buttons & ~previous;
        previous = buttons;
        if (!pressed)
            return 0;
        if (pressed == lastPress && now >= when && now - when < speed && count < 3)
            ++count;
        else
            count = 1;
        when = now;
        lastPress = pressed;
        return count;
    }
};

} // namespace ProBookELAN
#endif
