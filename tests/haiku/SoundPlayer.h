#pragma once
#include "MediaTypes.h"
class BSoundPlayer {
public:
    typedef void (*BufferProc)(void* cookie, void* buffer, size_t bytes, const media_raw_audio_format& fmt);
    BSoundPlayer(const media_raw_audio_format*, const char*, BufferProc, void*, void* cookie);
    status_t InitCheck() const;
    status_t Start();
    void Stop();
    void SetHasData(bool);
};
