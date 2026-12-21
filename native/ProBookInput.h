#ifndef PROBOOK_INPUT_H
#define PROBOOK_INPUT_H

#include <stdint.h>

// Versioned, read-only snapshot. No raw packets, coordinates or button states.
static const uint32_t kProBookStats = 0x50424934;
struct ProBookStats {
    uint32_t product, reads, errors, empty, invalid, packets, dropped, delivered;
    uint32_t primary, secondary, up, slow, maxUs;
    uint32_t touchSlots, otherSlot;
    uint32_t latency[8];
};

#endif
