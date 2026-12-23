// Exercise the same libavcodec entry points as Firefox. Read only locally
// generated access units paired with the packet sizes/PTS from FFmpeg's tee.
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <libavcodec/avcodec.h>
#include <libavutil/md5.h>

static enum AVPixelFormat software(AVCodecContext *c, const enum AVPixelFormat *list)
{
    (void)c;
    for (; *list != AV_PIX_FMT_NONE; ++list)
        if (*list == AV_PIX_FMT_YUV420P)
            return *list;
    return AV_PIX_FMT_NONE;
}

// Optional Linux timing pass. Keep one allocation across synchronous
// downloads, and fail if a previous frame is still in use.
static AVBufferRef *pool;
static const char *timing;

static void release_mapping(void *size, uint8_t *data)
{
    munmap(data, (uintptr_t)size);
}

static AVBufferRef *reuse(size_t size)
{
    if (!pool) {
        if (!strcmp(timing, "shared")) {
            void *ptr = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
            if (ptr == MAP_FAILED) return NULL;
            pool = av_buffer_create(ptr, size, release_mapping, (void *)size, 0);
            if (!pool) munmap(ptr, size);
        } else {
            pool = av_buffer_alloc(size);
        }
    }
    if (!pool || pool->size != size || !av_buffer_is_writable(pool)) return NULL;
    return av_buffer_ref(pool);
}

// Simulate Gecko allocating a single image with padded strides. The
// hardware decoder must not request these planes for its references.
static int shared_image(AVCodecContext *c, AVFrame *frame, int flags)
{
    (void)flags;
    if (c->hw_frames_ctx || c->pix_fmt != AV_PIX_FMT_YUV420P ||
        frame->format != c->pix_fmt || frame->width <= 0 || frame->width > 1920 ||
        frame->height <= 0 || frame->height > 1080)
        return AVERROR_INVALIDDATA;
    const int rows = (frame->height + 15) & ~15;
    const int pitch = ((frame->width + 63) & ~63) + 64;
    const int stride = ((frame->width/2 + 63) & ~63) + 64;
    const int y = pitch * rows, uv = stride * (rows/2);
    if (getenv("TEST_PLANES")) {
        for (int i = 0; i < 3; ++i) {
            frame->linesize[i] = i ? stride + 64 * (i-1) : pitch;
            size_t bytes = frame->linesize[i] * (i ? rows/2 : rows) + 256;
            frame->buf[i] = av_buffer_alloc(bytes);
            if (!frame->buf[i]) return AVERROR(ENOMEM);
            memset(frame->buf[i]->data, 0xa5, bytes);
            frame->data[i] = frame->buf[i]->data + 64 * (i+1);
        }
        return 0;
    }
    const size_t size = 64 + y + 2 * uv + 64;
    frame->buf[0] = timing ? reuse(size) : av_buffer_alloc(size);
    if (!frame->buf[0]) return AVERROR(ENOMEM);
    if (!timing) memset(frame->buf[0]->data, 0xa5, size);
    frame->data[0] = frame->buf[0]->data + 64;
    frame->data[1] = frame->data[0] + y;
    frame->data[2] = frame->data[1] + uv;
    frame->linesize[0] = pitch;
    frame->linesize[1] = frame->linesize[2] = stride;
    return 0;
}

static int receive(AVCodecContext *c, AVFrame *frame)
{
    int ret;
    while ((ret = avcodec_receive_frame(c, frame)) >= 0) {
        if (frame->format != AV_PIX_FMT_YUV420P || frame->width <= 0 || frame->height <= 0)
            return AVERROR_INVALIDDATA;
        if (timing) {
            av_frame_unref(frame);
            continue;
        }
        const int shared = getenv("TEST_SHARED_IMAGE") != NULL;
        for (int i = 0; shared && i < (getenv("TEST_PLANES") ? 3 : 1); ++i) {
            const AVBufferRef *buf = frame->buf[i];
            if (!buf) return AVERROR_INVALIDDATA;
            for (int j = 0; j < 64; ++j)
                if (buf->data[j] != 0xa5 || buf->data[buf->size-1-j] != 0xa5)
                    return AVERROR_INVALIDDATA;
        }
        struct AVMD5 *md = av_md5_alloc();
        if (!md) return AVERROR(ENOMEM);
        av_md5_init(md);
        for (int i = 0; i < 3; ++i) {
            int w = i ? (frame->width+1)/2 : frame->width;
            int h = i ? (frame->height+1)/2 : frame->height;
            if (!frame->data[i] || frame->linesize[i] < w) {
                av_free(md);
                return AVERROR_INVALIDDATA;
            }
            for (int y = 0; y < h; ++y) {
                const uint8_t *row = frame->data[i] + y * frame->linesize[i];
                av_md5_update(md, row, w);
                if (shared && !getenv("TEST_ALLOW_PADDING"))
                    for (int j = w; j < frame->linesize[i]; ++j)
                        if (row[j] != 0xa5) {
                            av_free(md);
                            return AVERROR_INVALIDDATA;
                        }
            }
        }
        uint8_t digest[16];
        av_md5_final(md, digest);
        av_free(md);
        printf("%" PRId64 " %dx%d ", frame->pts, frame->width, frame->height);
        for (int j = 0; j < 16; ++j) printf("%02x", digest[j]);
        puts("");
        av_frame_unref(frame);
    }
    return ret;
}

int main(int argc, char **argv)
{
    if (argc != 2 && (argc != 3 || (strcmp(argv[2], "shared") && strcmp(argv[2], "private"))))
        return 2;
    if (argc == 3) timing = argv[2];
    const AVCodec *codec = avcodec_find_decoder_by_name(argv[1]);
    AVCodecContext *c = avcodec_alloc_context3(codec);
    AVFrame *frame = av_frame_alloc();
    AVPacket *packet = av_packet_alloc();
    FILE *sizes = fopen("sizes", "r");
    int ok = 0;
    if (!sizes || !codec || !c || !frame || !packet) goto end;
    c->get_format = software;
    c->thread_count = 4;
    if (getenv("TEST_SHARED_IMAGE")) c->get_buffer2 = shared_image;
    if (avcodec_open2(c, codec, NULL) < 0) goto end;
    char line[512];
    while (fgets(line, sizeof(line), sizes)) {
        if (line[0] == '#') continue;
        int size;
        int64_t dts, pts;
        if (sscanf(line, "0,%" SCNd64 ",%" SCNd64 ",%*d,%d", &dts, &pts, &size) != 3
            || size <= 0 || size > 16777216 || av_new_packet(packet, size) < 0
            || fread(packet->data, 1, size, stdin) != (size_t)size) goto end;
        packet->pts = pts;
        packet->dts = dts;
        if (avcodec_send_packet(c, packet) < 0 || receive(c, frame) != AVERROR(EAGAIN)) goto end;
        av_packet_unref(packet);
    }
    ok = fgetc(stdin) == EOF && avcodec_send_packet(c, NULL) == 0 && receive(c, frame) == AVERROR_EOF;
end:
    if (sizes) fclose(sizes);
    av_packet_free(&packet);
    av_frame_free(&frame);
    avcodec_free_context(&c);
    av_buffer_unref(&pool);
    return ok ? 0 : 1;
}
