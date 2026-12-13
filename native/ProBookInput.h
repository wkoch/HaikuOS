#ifndef PROBOOK_INPUT_H
#define PROBOOK_INPUT_H

#include <stdint.h>

// Versioned, read-only snapshot. No raw packets, coordinates or button states.
static const uint32_t kProBookStats = 0x50424931;
struct ProBookStats {
    uint32_t product, reads, errors, empty, invalid, packets, dropped, delivered;
};

#endif
