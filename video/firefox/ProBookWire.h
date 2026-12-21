// SPDX-License-Identifier: LGPL-2.1-or-later
// Private, same-build, same-host test protocol. No pointers or Vulkan handles.
// The two OPAQUE_FDs travel separately via SCM_RIGHTS (memory, timeline).
#ifndef PROBOOK_WIRE_H
#define PROBOOK_WIRE_H
#include <stdint.h>
typedef struct AVFrame AVFrame;

typedef struct PBWire {
    uint64_t size, timeline;
    int64_t pts;
    uint32_t version, index;
    uint32_t width, height, coded_width, coded_height;
    uint32_t operation, profile;
    uint32_t usage, img_flags, handle_types, memory_type, dedicated;
    uint32_t families, qfs[64];
    uint8_t device[16], driver[16];
} PBWire;

// The caller owns all nonnegative fds on return, including on error.
int av_probook_export(AVFrame *src, PBWire *wire, int fds[2]);
int av_probook_import(AVFrame *dst, const PBWire *wire, int fds[2]);
int av_probook_release(AVFrame *dst, uint64_t *timeline);
int av_probook_reclaim(AVFrame *src, uint64_t timeline);
#endif
