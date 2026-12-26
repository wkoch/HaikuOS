// SPDX-License-Identifier: LGPL-2.1-or-later
// Private, same-build, same-host test protocol. No pointers or Vulkan handles.
// The two OPAQUE_FDs travel separately via SCM_RIGHTS (memory, timeline).
#ifndef PROBOOK_WIRE_H
#define PROBOOK_WIRE_H
#include <stdint.h>
#include <string.h>
typedef struct AVFrame AVFrame;

typedef struct PBWire {
    uint64_t serial, size, timeline;
    uint32_t reuse, reserved;
    int64_t pts;
    uint32_t version, index;
    uint32_t width, height, coded_width, coded_height;
    uint32_t operation, profile;
    uint32_t usage, img_flags, handle_types, memory_type, dedicated;
    uint32_t families, qfs[64];
    uint8_t device[16], driver[16];
} PBWire;

// Direct-mapped import cache for one socket pair. Keep at most 64 MiB
// of allocation references and never reuse on a partial metadata match.
enum { PB_SLOTS = 8, PB_SLOT_BYTES = 8 * 1024 * 1024 };
static inline int pb_cacheable(const PBWire *w)
{
    return w->serial && w->size && w->size <= PB_SLOT_BYTES;
}

static inline int pb_matches(const PBWire *prev, const PBWire *next)
{
    if (!pb_cacheable(next) || prev->serial != next->serial)
        return 0;
    PBWire normalized = *next;
    normalized.timeline = prev->timeline;
    normalized.pts = prev->pts;
    normalized.index = prev->index;
    normalized.reuse = prev->reuse;
    return !memcmp(prev, &normalized, sizeof(normalized));
}

// The caller owns all nonnegative fds on return, including on error.
int av_probook_export(AVFrame *src, PBWire *wire, int fds[2], const PBWire *slots);
int av_probook_resume(AVFrame *dst, const PBWire *wire);
int av_probook_import(AVFrame *dst, const PBWire *wire, int fds[2]);
int av_probook_release(AVFrame *dst, uint64_t *timeline);
int av_probook_cancel_export(AVFrame *src, uint64_t timeline);
int av_probook_reclaim(AVFrame *src, uint64_t timeline);
#endif
