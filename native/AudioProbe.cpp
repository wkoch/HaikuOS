// Default invocation only queries the Media Kit. Only --test opens a stream.
#include <Application.h>
#include <MediaRecorder.h>
#include <MediaRoster.h>
#include <OS.h>
#include <SoundPlayer.h>
#include "ProBookTone.h"
#include <stdio.h>
#include <string.h>
#include "AudioLevel.h"

static void Play(void* cookie, void* buffer, size_t bytes, const media_raw_audio_format& fmt)
{
    memset(buffer, 0, bytes);
    if (fmt.format == media_raw_audio_format::B_AUDIO_FLOAT && fmt.channel_count == 2
        && fmt.frame_rate == 48000 && fmt.byte_order == B_MEDIA_HOST_ENDIAN)
        static_cast<ProBookTone*>(cookie)->Fill(static_cast<float*>(buffer), bytes / 8);
}

static bool Tone()
{
    ProBookTone tone;
    media_raw_audio_format fmt = {48000, 2, media_raw_audio_format::B_AUDIO_FLOAT,
        B_MEDIA_HOST_ENDIAN, 0};
    BSoundPlayer player(&fmt, "ProBook output test", Play, nullptr, &tone);
    if (player.InitCheck() != B_OK || player.Start() != B_OK)
        return false;
    player.SetHasData(true);
    snooze(1300000);
    player.Stop();
    return tone.frame >= 38400;
}

struct Meter {
    int32 peak = -1;
    int32 buffers = 0;
};

static void Measure(void* cookie, bigtime_t, void* data, size_t size,
    const media_format& format)
{
    if (!data || !size)
        return;
    auto* meter = static_cast<Meter*>(cookie);
    atomic_add(&meter->buffers, 1);
    const auto& audio = format.u.raw_audio;
    if (format.type != B_MEDIA_RAW_AUDIO || !audio.channel_count
        || audio.channel_count > 64 || audio.byte_order != B_MEDIA_HOST_ENDIAN)
        return;
    int range;
    switch (audio.format) {
        case media_raw_audio_format::B_AUDIO_FLOAT:
            range = MeterRange<float>(data, size, audio.channel_count, 1); break;
        case media_raw_audio_format::B_AUDIO_DOUBLE:
            range = MeterRange<double>(data, size, audio.channel_count, 1); break;
        case media_raw_audio_format::B_AUDIO_SHORT:
            range = MeterRange<int16_t>(data, size, audio.channel_count, 32768); break;
        case media_raw_audio_format::B_AUDIO_INT:
            range = MeterRange<int32_t>(data, size, audio.channel_count, 2147483648.0); break;
        default:
            return;
    }
    if (range > atomic_get(&meter->peak))
        atomic_set(&meter->peak, range);
}

static const char* Test(const media_node& input, const media_output& output)
{
    Meter meter;
    BMediaRecorder recorder("ProBook microphone test", B_MEDIA_RAW_AUDIO);
    if (recorder.InitCheck() != B_OK || recorder.SetHooks(Measure, nullptr, &meter) != B_OK)
        return "init_error";
    if (recorder.Connect(input, &output, &output.format) != B_OK)
        return "connect_error";
    if (recorder.Start() != B_OK)
        return "start_error";
    // BMediaRecorder starts only the clock for a time source. MultiAudio
    // also requires B_STARTED before it will send any capture buffers.
    if ((input.kind & B_TIME_SOURCE) != 0)
        BMediaRoster::CurrentRoster()->StartNode(input, 0);
    snooze(4000000);
    recorder.Stop();
    recorder.Disconnect();
    if (atomic_get(&meter.buffers) == 0)
        return "no_buffers";
    int peak = atomic_get(&meter.peak);
    if (peak < 0)
        return "unknown_format";
    if (peak == 0)
        return "flat";
    return peak < 10 ? "low" : "signal";
}

int main(int argc, char** argv)
{
    bool test = argc == 2 && strcmp(argv[1], "--test") == 0;
    BApplication app("application/x-vnd.wkoch-ProBookAudio");
    if (argc == 2 && strcmp(argv[1], "--tone") == 0) {
        puts(Tone() ? "audio_output sent" : "audio_output failed");
        return 0;
    }
    status_t status = B_OK;
    BMediaRoster* roster = BMediaRoster::Roster(&status);
    if (roster == nullptr) {
        printf("audio_input roster_error=%ld\n", (long)status);
        return 0;
    }
    media_node input;
    status = roster->GetAudioInput(&input);
    if (status != B_OK) {
        printf("audio_input default_error=%ld\n", (long)status);
        return 0;
    }
    media_output output;
    int32 count = 0;
    status = roster->GetFreeOutputsFor(input, &output, 1, &count, B_MEDIA_RAW_AUDIO);
    if (status != B_OK)
        printf("audio_input query_error=%ld\n", (long)status);
    else if (count == 0)
        puts("audio_input no_free_output");
    else if (test)
        printf("audio_input %s\n", Test(input, output));
    else
        printf("audio_input available channels=%u rate=%.0f\n",
            (unsigned)output.format.u.raw_audio.channel_count,
            output.format.u.raw_audio.frame_rate);
    roster->ReleaseNode(input);
    return 0;
}
