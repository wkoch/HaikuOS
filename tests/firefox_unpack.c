// Exercise the actual private FFmpeg UV splitter with padded planes.
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define AV_CEIL_RSHIFT(v, n) (((v) + (1 << (n)) - 1) >> (n))
typedef struct AVFrame {
    int width, height;
    uint8_t *data[3];
    int linesize[3];
} AVFrame;
#include "ProBookCPU.h"

int main(void)
{
    const int widths[] = { 1, 2, 31, 33, 425, 426, 854, 1919, 1920 };
    for (size_t i = 0; i < sizeof(widths)/sizeof(widths[0]); ++i) {
        int w = (widths[i]+1)/2;
        int stride = 2*w+19;
        uint8_t uv[3*stride], u[3*(w+3)], v[3*(w+7)];
        memset(u, 0xaa, sizeof(u));
        memset(v, 0xbb, sizeof(v));
        for (size_t k = 0; k < sizeof(uv); k++)
            uv[k] = (uint8_t)(53*k);
        AVFrame f = { widths[i], 5, {NULL, u, v}, {0, w+3, w+7} };
        pb_unpack(&f, uv, stride, 1);
        for (int y = 0; y < 3; ++y) {
            for (int x = 0; x < w; ++x) {
                assert(u[y*(w+3)+x] == uv[y*stride+2*x]);
                assert(v[y*(w+7)+x] == uv[y*stride+2*x+1]);
            }
            for (int x = w; x < w+3; ++x) assert(u[y*(w+3)+x] == 0xaa);
            for (int x = w; x < w+7; ++x) assert(v[y*(w+7)+x] == 0xbb);
        }
    }
}
