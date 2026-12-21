// SPDX-License-Identifier: LGPL-2.1-or-later
// Included by hwcontext_vulkan.c. UV may live in the driver's download
// buffer or a host mapping. Both remain valid until this function returns.
static void pb_unpack(AVFrame *dst, const uint8_t *uv, size_t stride, int staged)
{
    const int w = AV_CEIL_RSHIFT(dst->width, 1);
    const int h = AV_CEIL_RSHIFT(dst->height, 1);
    for (int y = 0; y < h; ++y) {
        const uint8_t *row = uv + (size_t)y * stride;
        uint8_t *u = dst->data[1] + (size_t)y * dst->linesize[1];
        uint8_t *v = dst->data[2] + (size_t)y * dst->linesize[2];
        for (int x = 0; x < w; ++x) {
            u[x] = row[2*x];
            v[x] = row[2*x+1];
        }
    }
    const char *trace = getenv("PROBOOK_VIDEO_TRACE");
    if (trace && !strcmp(trace, "1"))
        fprintf(stderr, "probook_unpack %s\n", staged ? "staged" : "host");
}
