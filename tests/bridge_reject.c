// Linux test executable only. Refuse the import before acquiring ownership.
#include <stdio.h>
#include <libavutil/frame.h>
#include <libavutil/ProBookWire.h>

int av_probook_import(AVFrame *dst, const PBWire *wire, int fds[2])
{
    fprintf(stderr, "probook_test refused\n");
    return AVERROR(ENOSYS);
}
