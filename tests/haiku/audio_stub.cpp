// Host stand-in for the Haiku Media Kit, used to compile and run the audio
// probe. AP_MODE selects the simulated situation.
#include <OS.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include "MediaTypes.h"
#include "BMediaRoster.h"
#include "MediaRecorder.h"
#include "SoundPlayer.h"

static int gMode = [] { const char* e = getenv("AP_MODE"); return e ? atoi(e) : 0; }();
static bigtime_t gNow = 0;

int32_t atomic_add(int32_t* v, int32_t a) { return __atomic_fetch_add(v, a, __ATOMIC_SEQ_CST); }
int32_t atomic_get(int32_t* v) { return __atomic_load_n(v, __ATOMIC_SEQ_CST); }
void atomic_set(int32_t* v, int32_t n) { __atomic_store_n(v, n, __ATOMIC_SEQ_CST); }
bigtime_t system_time(void) { return gNow; }
void snooze(bigtime_t us) { gNow += us; }
status_t snooze_until(bigtime_t when, int32_t) { gNow = when; return B_OK; }
status_t get_system_info(system_info*) { return B_OK; }
status_t get_cpu_info(uint32_t, int32_t, cpu_info*) { return B_OK; }
status_t get_next_team_info(int32_t*, team_info*) { return B_BAD_VALUE; }

static media_output gOutput;
static BMediaRoster gRoster;

BMediaRoster* BMediaRoster::Roster(status_t* out)
{
    if (gMode == 1) { *out = B_ERROR; return nullptr; }
    *out = B_OK;
    return &gRoster;
}
BMediaRoster* BMediaRoster::CurrentRoster() { return &gRoster; }
status_t BMediaRoster::GetAudioInput(media_node* out)
{
    if (gMode == 2) return B_ERROR;
    *out = media_node{};
    out->kind = (gMode == 40) ? B_TIME_SOURCE : 0;
    return B_OK;
}
status_t BMediaRoster::GetFreeOutputsFor(const media_node&, media_output* out,
    int32_t, int32_t* count, media_type)
{
    if (gMode == 3) return B_ERROR;
    *count = (gMode == 4) ? 0 : 1;
    if (*count) *out = gOutput;
    return B_OK;
}
status_t BMediaRoster::ReleaseNode(const media_node&) { return B_OK; }
status_t BMediaRoster::StartNode(const media_node&, uint32) { return B_OK; }

struct BMediaRecorder::Impl {
    BMediaRecorder::Hook hook{};
    void* kw{};
    void* cookie{};
};
static BMediaRecorder::Impl gRec;

BMediaRecorder::BMediaRecorder(const char*, media_type) { impl = &gRec; }
status_t BMediaRecorder::InitCheck() const { return gMode == 10 ? B_ERROR : B_OK; }
status_t BMediaRecorder::SetHooks(Hook h, void* kw, void* c)
{
    if (gMode == 12) return B_ERROR;
    impl->hook = h; impl->kw = kw; impl->cookie = c;
    return B_OK;
}
status_t BMediaRecorder::Connect(const media_node&, const media_output*, const media_format*)
{
    return gMode == 13 ? B_ERROR : B_OK;
}
status_t BMediaRecorder::Start() { return gMode == 14 ? B_ERROR : B_OK; }

status_t BMediaRecorder::Stop()
{
    if (gMode == 43) return B_OK;
    if (!impl || !impl->hook) return B_OK;
    if (gMode == 41) {
        media_format f{}; f.type = B_MEDIA_RAW_AUDIO;
        f.u.raw_audio.frame_rate = 48000; f.u.raw_audio.channel_count = 2;
        impl->hook(impl->cookie, 0, nullptr, 0, f);
        return B_OK;
    }
    if (gMode == 42 || gMode == 44) {
        media_format f{}; f.type = B_MEDIA_RAW_AUDIO;
        f.u.raw_audio.frame_rate = 48000; f.u.raw_audio.channel_count = 2;
        f.u.raw_audio.format = 99;
        f.u.raw_audio.byte_order = B_MEDIA_HOST_ENDIAN;
        float buf[4] = {};
        impl->hook(impl->cookie, 0, buf, sizeof(buf), f);
        if (gMode == 44) {
            f.type = B_MEDIA_UNKNOWN_TYPE;
            impl->hook(impl->cookie, 0, buf, sizeof(buf), f);
        }
        return B_OK;
    }
    media_format f{}; f.type = B_MEDIA_RAW_AUDIO;
    f.u.raw_audio.frame_rate = 48000; f.u.raw_audio.channel_count = 2;
    f.u.raw_audio.format = (gMode == 20) ? media_raw_audio_format::B_AUDIO_DOUBLE
        : (gMode == 21) ? media_raw_audio_format::B_AUDIO_SHORT
        : (gMode == 22) ? media_raw_audio_format::B_AUDIO_INT
        : media_raw_audio_format::B_AUDIO_FLOAT;
    f.u.raw_audio.byte_order = B_MEDIA_HOST_ENDIAN;
    float buf[2048];
    memset(buf, 0, sizeof(buf));
    for (unsigned i = 0; i < 1024; ++i) {
        float v = (gMode == 23) ? 0.5f * ((i % 2) ? 1 : -1)
            : (gMode == 24) ? 0.001f * ((i % 2) ? 1 : -1) : 0.0f;
        buf[2*i] = v; buf[2*i+1] = v;
    }
    const int reps = (gMode == 23 || gMode == 24) ? 12 : 1;
    for (int r = 0; r < reps; ++r)
        impl->hook(impl->cookie, 0, buf, sizeof(buf), f);
    if (gMode == 26) {
        f.u.raw_audio.channel_count = 0;
        impl->hook(impl->cookie, 0, buf, sizeof(buf), f);
    }
    return B_OK;
}
status_t BMediaRecorder::Disconnect() { return B_OK; }

struct SPImpl {
    BSoundPlayer::BufferProc proc{};
    void* cookie{};
    bool started{};
    media_raw_audio_format fmt{};
};
static SPImpl gSP;

BSoundPlayer::BSoundPlayer(const media_raw_audio_format* fmt, const char*,
    BufferProc p, void*, void* cookie)
{
    gSP.proc = p; gSP.cookie = cookie;
    if (fmt) gSP.fmt = *fmt;
}
status_t BSoundPlayer::InitCheck() const { return gMode == 30 ? B_ERROR : B_OK; }
status_t BSoundPlayer::Start()
{
    if (gMode == 31) return B_ERROR;
    gSP.started = true;
    if (!gSP.proc) return B_OK;
    static float buf[48000 * 2];
    for (size_t done = 0; done < 48000; done += 4800) {
        size_t n = (48000 - done < 4800) ? 48000 - done : 4800;
        memset(buf, 0, n * 2 * sizeof(float));
        gSP.proc(gSP.cookie, buf, n * 2 * sizeof(float), gSP.fmt);
    }
    return B_OK;
}
void BSoundPlayer::Stop() { gSP.started = false; }
void BSoundPlayer::SetHasData(bool) {}
