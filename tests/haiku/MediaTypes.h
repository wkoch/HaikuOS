// Subset of the Haiku Media Kit audio types used by native/AudioProbe.cpp.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <OS.h>
struct media_raw_audio_format {
    enum format_type { B_AUDIO_UCHAR, B_AUDIO_SHORT, B_AUDIO_INT, B_AUDIO_FLOAT, B_AUDIO_DOUBLE };
    float frame_rate;
    uint32 channel_count;
    uint32 format;
    uint32 byte_order;
    size_t buffer_size;
};
enum { B_MEDIA_HOST_ENDIAN = 0, B_MEDIA_BIG_ENDIAN = 1 };
enum media_type { B_MEDIA_RAW_AUDIO = 0x72617761, B_MEDIA_UNKNOWN_TYPE = 0 };
struct media_format {
    media_type type;
    union { media_raw_audio_format raw_audio; } u;
};
struct media_node_id { int32 id; int32 port; };
struct media_node {
    media_node_id node;
    uint32 kind;
};
enum { B_TIME_SOURCE = 0x10 };
struct media_output {
    media_node_id node;
    media_format format;
};
