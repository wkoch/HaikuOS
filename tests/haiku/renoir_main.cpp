// Harness that drives the exported entry points of native/Renoir.cpp.
// RENOIR_MODE selects the simulated hardware condition (see renoir_stub.cpp).
#include <kernel.h>
#include <KernelExport.h>
#include <Drivers.h>
#include <PCI.h>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "Renoir.h"
#include "RenoirStage.h"

using namespace ProBookGPU;

extern "C" status_t init_hardware();
extern "C" status_t init_driver();
extern "C" void uninit_driver();
extern "C" const char** publish_devices();
extern "C" device_hooks* find_device(const char* name);

static int gMode = 0;

int main(int argc, char** argv)
{
    gMode = argc > 1 ? atoi(argv[1]) : 0;
    char buf[8];
    snprintf(buf, sizeof(buf), "%d", gMode);
    setenv("RENOIR_MODE", buf, 1);
    // Re-read the stub mode: renoir_stub reads RENOIR_MODE at static init, so
    // the environment must be set before the process starts. The test always
    // passes it; argc is only a sanity check.
    const char* env = getenv("RENOIR_MODE");
    (void)env;

    status_t hw = init_hardware();
    if (gMode == 1 || gMode == 4) {
        assert(hw != B_OK);
        return 0;
    }
    assert(hw == B_OK);
    status_t drv = init_driver();
    assert(drv == B_OK);
    assert(publish_devices() != nullptr);
    assert(strcmp(publish_devices()[0], kNode) == 0);
    device_hooks* hooks = find_device(kNode);
    assert(hooks != nullptr);
    assert(find_device("other") == nullptr);
    void* cookie = nullptr;
    assert(hooks->open(kNode, 0, &cookie) == B_OK);

    Snapshot snap{};
    assert(hooks->control(cookie, kSnapshot, &snap, sizeof(snap)) == B_OK);
    assert(snap.vendor == (gMode == 3 ? 0x1234 : 0x1002));
    assert(snap.device == (gMode == 3 ? 0x1111 : 0x1636));
    assert(snap.memoryEnabled && snap.masterEnabled);
    assert(snap.bootInBar0 == (gMode != 2));

    VideoMemory mem{};
    assert(hooks->control(cookie, kVideoMemory, &mem, sizeof(mem)) == B_OK);
    if (gMode == 3)
        assert(mem.capacityKiB == 16384);
    else if (gMode == 2)
        assert(mem.capacityKiB == 0);
    else
        assert(mem.capacityKiB == 524288 && mem.visibleKiB == 262144);

    LayoutCheck layout{};
    assert(hooks->control(cookie, kLayout, &layout, sizeof(layout)) == B_OK);
    if (gMode == 2)
        assert(layout.windowMiB == 0);
    else if (gMode == 3)
        assert(layout.windowMiB == 16 && layout.relocated == 0);
    else
        assert(layout.windowMiB == 16 && layout.relocated == 0);

    FirmwareCheck fw{};
    assert(hooks->control(cookie, kFirmwareCheck, &fw, sizeof(fw)) == B_OK);
    if (gMode == 0 || gMode == 3) {
        assert(fw.sdmaVersion == 0x28 && fw.sdmaBytes == 17152);
        assert(fw.vcnVersion == 0x08118012 && fw.vcnBytes == 406976);
    } else if (gMode & 0x40) {
        assert(fw.sdmaBytes == 0 && fw.vcnBytes == 0);
    } else if (gMode & 0x10) {
        assert(fw.sdmaBytes == 0 && fw.vcnBytes == 406976);
    } else if (gMode & 0x20) {
        assert(fw.sdmaBytes == 17152 && fw.vcnBytes == 0);
    }

    MemoryCheck stage{};
    assert(hooks->control(cookie, kMemoryCheck, &stage, sizeof(stage)) == B_OK);
    if (gMode == 6) {
        assert(stage.mappedPages == 0);
    } else {
        assert(stage.mappedPages == Stage::kMapped);
        assert(stage.physicalRuns == 1);
    }

    DmaCheck dma{};
    status_t dmaRc = hooks->control(cookie, kDmaCheck, &dma, sizeof(dma));
    MemoryCheck full{};
    status_t fullRc = hooks->control(cookie, kFullHD, &full, sizeof(full));
    if (gMode == 0 || gMode == 3) {
        assert(dmaRc == B_OK && fullRc == B_OK);
        assert(dma.contiguousBytes == sizeof(FullHD::table));
        assert(dma.identityPages == FullHD::kBacking);
        assert(dma.frame.mappedPages == FullHD::kMapped && dma.frame.physicalRuns);
        assert(full.mappedPages == FullHD::kMapped);
        // Repeating returns the cached state without allocating again.
        DmaCheck again{};
        assert(hooks->control(cookie, kDmaCheck, &again, sizeof(again)) == B_OK);
        assert(again.frame.mappedPages == dma.frame.mappedPages);
    } else if (gMode == 6) {
        assert(dmaRc != B_OK && fullRc != B_OK);
    } else {
        assert(dmaRc == B_OK || dmaRc == B_NOT_SUPPORTED);
    }
    // Bad arguments.
    assert(hooks->control(cookie, kSnapshot, nullptr, 0) == B_BAD_VALUE);
    assert(hooks->control(cookie, 0xdead, &snap, sizeof(snap)) == B_BAD_VALUE);
    size_t n = 0;
    assert(hooks->read(cookie, 0, &snap, &n) == B_NOT_ALLOWED && n == 0);
    assert(hooks->write(cookie, 0, &snap, &n) == B_NOT_ALLOWED && n == 0);
    assert(hooks->close(cookie) == B_OK);
    uninit_driver();
    return 0;
}
