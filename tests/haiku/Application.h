// Minimal BApplication stand-in for host compilation of the panel tools.
#pragma once
#include <OS.h>
class BApplication {
public:
    explicit BApplication(const char*) {}
    status_t InitCheck() const { return B_OK; }
    int32 Run() { return 0; }
};
