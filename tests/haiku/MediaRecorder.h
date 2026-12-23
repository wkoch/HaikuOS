#pragma once
#include <OS.h>
#include "MediaTypes.h"
class BMediaRecorder {
public:
    typedef void (*Hook)(void* cookie, bigtime_t when, void* data, size_t size, const media_format& format);
    BMediaRecorder(const char* name, media_type type);
    status_t InitCheck() const;
    status_t SetHooks(Hook, void*, void* cookie);
    status_t Connect(const media_node&, const media_output*, const media_format*);
    status_t Start();
    status_t Stop();
    status_t Disconnect();
    struct Impl;
    Impl* impl;
};
