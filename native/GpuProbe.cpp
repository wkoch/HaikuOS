#include <Application.h>
#include <OS.h>
#include <vector>
#include <Screen.h>
#include <Window.h>
#include <GLView.h>
#include <GL/gl.h>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include "Renoir.h"

// Counter snapshots for the isolated browser benchmark. No process names.
static int Cpu()
{
    system_info system {};
    if (get_system_info(&system) != B_OK || !system.cpu_count)
        return 1;
    std::vector<cpu_info> cores(system.cpu_count);
    if (get_cpu_info(0, system.cpu_count, cores.data()) != B_OK)
        return 1;
    bigtime_t total = 0;
    for (const auto& core : cores)
        total += core.active_time;
    printf("%lld %lld %u\n", (long long)system_time(), (long long)total, system.cpu_count);
    return 0;
}

int main(int argc, char** argv)
{
    if (argc == 2 && !strcmp(argv[1], "--cpu"))
        return Cpu();
    if (argc == 2 && !strcmp(argv[1], "--full-hd")) {
        ProBookGPU::DmaCheck test{};
        const auto& m = test.frame;
        int fd = open("/dev/misc/probook_gpu", O_RDONLY);
        bool ok = fd >= 0 && ioctl(fd, ProBookGPU::kDmaCheck, &test, sizeof(test)) == 0;
        if (fd >= 0)
            close(fd);
        if (!ok || test.contiguousBytes != 32768 || test.identityPages != 4060
            || m.mappedPages != 4052 || !m.physicalRuns || m.physicalRuns > 4060
            || m.commandBytes != 2048 || m.copyBytes != 8296448) {
            puts("gpu_fullhd unavailable");
            return 1;
        }
        printf("gpu_table contiguous=%u identity_pages=%u installed=0\n",
            test.contiguousBytes, test.identityPages);
        printf("gpu_fullhd pages=%u runs=%u commands=%u copy=%u submitted=0\n",
            m.mappedPages, m.physicalRuns, m.commandBytes, m.copyBytes);
        return 0;
    }
    BApplication app("application/x-vnd.ProBook.GPU");
    ProBookGPU::Snapshot s {};
    int fd = open("/dev/misc/probook_gpu", O_RDONLY);
    if (fd >= 0 && ioctl(fd, ProBookGPU::kSnapshot, &s, sizeof(s)) == 0) {
        printf("gpu_pci %04x:%04x revision=%u mem=%u master=%u bar0_kib=%llu "
               "bar2_kib=%llu bar5_kib=%llu\n", s.vendor, s.device, s.revision,
               s.memoryEnabled, s.masterEnabled, (unsigned long long)(s.bar0Bytes / 1024),
               (unsigned long long)(s.bar2Bytes / 1024), (unsigned long long)(s.bar5Bytes / 1024));
        printf("gpu_boot width=%u height=%u stride=%u in_bar0=%u\n",
               s.width, s.height, s.stride, s.bootInBar0);
        ProBookGPU::VideoMemory video{};
        if (ioctl(fd, ProBookGPU::kVideoMemory, &video, sizeof(video)) == 0 && video.capacityKiB)
            printf("gpu_memory capacity_kib=%u visible_kib=%u\n", video.capacityKiB, video.visibleKiB);
        else
            puts("gpu_memory unavailable");
        ProBookGPU::LayoutCheck layout{};
        if (ioctl(fd, ProBookGPU::kLayout, &layout, sizeof(layout)) == 0 && layout.windowMiB)
            printf("gpu_layout source=%s window_mib=%u relocated=%u\n",
                s.vendor == 0x1002 ? "mmhub" : "virtual", layout.windowMiB, layout.relocated);
        else
            puts("gpu_layout unavailable");
        ProBookGPU::FirmwareCheck fw{};
        if (ioctl(fd, ProBookGPU::kFirmwareCheck, &fw, sizeof(fw)) == 0)
            printf("gpu_firmware sdma=%08x bytes=%u vcn=%08x bytes=%u uploaded=0\n",
                fw.sdmaVersion, fw.sdmaBytes, fw.vcnVersion, fw.vcnBytes);
        else
            puts("gpu_firmware unavailable");
        ProBookGPU::MemoryCheck m{};
        if (ioctl(fd, ProBookGPU::kMemoryCheck, &m, sizeof(m)) == 0 && m.mappedPages)
            printf("gpu_staging pages=%u runs=%u commands=%u copy=%u submitted=0\n",
                m.mappedPages, m.physicalRuns, m.commandBytes, m.copyBytes);
        else
            puts("gpu_staging unavailable");
    } else
        puts("gpu_pci unavailable");
    if (fd >= 0)
        close(fd);

    BScreen screen;
    accelerant_device_info device {};
    if (screen.GetDeviceInfo(&device) == B_OK)
        printf("gpu_display %.32s\n", device.name);
    fflush(stdout);
    // Attach a small hidden view to initialize the actual Haiku GL add-on.
    BRect rect(0, 0, 63, 63);
    auto* window = new BWindow(rect, "ProBook GPU", B_TITLED_WINDOW, B_NOT_CLOSABLE);
    auto* view = new BGLView(rect, "probe", B_FOLLOW_NONE, 0, BGL_RGB | BGL_DOUBLE);
    window->AddChild(view);
    view->LockGL();
    const char* name = (const char*)glGetString(GL_RENDERER);
    if (name)
        printf("gpu_renderer %.128s\n", name);
    GLubyte pixel[4] = {};
    glClearColor(0.25f, 0.5f, 0.75f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glReadPixels(1, 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
    bool ok = name && glGetError() == GL_NO_ERROR && pixel[0] >= 62 && pixel[0] <= 65
        && pixel[1] >= 126 && pixel[1] <= 129 && pixel[2] >= 190 && pixel[2] <= 193;
    view->UnlockGL();
    window->Quit();
    printf("gpu_gl_pixel %s\n", ok ? "ok" : "unavailable");
    return ok ? 0 : 1;
}
