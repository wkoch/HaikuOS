"""Exercise the PCI resource decoder and the exact hardware gate without a GPU."""
from pathlib import Path
import subprocess
import tempfile
import unittest


class Renoir(unittest.TestCase):
    def test_sdma(self):
        root = Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory() as tmp:
            for name in ("sdma_sim", "sdma_ring", "gart"):
                with self.subTest(program=name):
                    binary = Path(tmp) / name
                    subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-O2",
                                    "-I", root / "native", root / f"tests/{name}.cpp",
                                    "-o", binary], check=True)
                    subprocess.run([binary], check=True, timeout=30)

    def test_discovery(self):
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp) / 'probe'
            subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
                            '-I', Path(__file__).resolve().parents[1] / 'native',
                            '-x', 'c++', '-', '-o', binary], check=True, text=True, input=r"""
#include "Renoir.h"
#include <cassert>

struct PCI {
    unsigned vendor_id, device_id, revision, class_base, class_sub, header_type;
    struct {
        struct {
            unsigned subsystem_vendor_id, subsystem_id;
            uint32_t base_registers[6], base_register_sizes[6], base_register_flags[6];
        } h0;
    } u;
};
struct Boot {
    int width, height, depth, bytes_per_row;
    uint64_t physical_frame_buffer;
};
int main() {
    using namespace ProBookGPU;
    PCI p{0x1002,0x1636,0xc6,3,0,0x80,{}};
    auto& h = p.u.h0;
    h.subsystem_vendor_id = 0x103c;
    h.subsystem_id = 0x8735;
    assert(Supported(p));
    h.subsystem_id++;
    assert(!Supported(p));
    h.subsystem_id--;
    p.class_sub++;
    assert(!Supported(p));
    p.class_sub--;
    p.device_id++;
    assert(!Supported(p));
    p.device_id--;

    h.base_registers[1] = 2;
    h.base_register_sizes[0] = 0x10000000;
    h.base_register_flags[0] = 12;
    h.base_registers[5] = 0xf0000000;
    h.base_register_sizes[5] = 0x80000;
    Boot fb{1920,1080,32,7680,0x200100000ULL};
    auto s = Inspect(p, 6, &fb);
    assert(s.memoryEnabled && s.masterEnabled && s.bootInBar0 && s.stride == 7680);
    assert(s.bar0Bytes == 256*1024*1024 && s.bar5Bytes == 512*1024);
    assert(!Memory(h, 1).bytes && !Memory(h, 6).bytes);
    fb.physical_frame_buffer = 0x210000000ULL - 7680*1080;
    assert(Inspect(p, 2, &fb).bootInBar0);
    ++fb.physical_frame_buffer;
    assert(!Inspect(p, 2, &fb).bootInBar0);
    fb.physical_frame_buffer = UINT64_MAX-7;
    assert(!Inspect(p, 2, &fb).bootInBar0);
    fb.bytes_per_row = 32;
    assert(!Inspect(p, 2, &fb).width);
    h.base_register_sizes[0] = 0;
    h.base_register_sizes[1] = 2;
    assert(Memory(h, 0).bytes == 0x200000000ULL);
    h.base_register_flags[5] = 4;
    assert(!Memory(h, 5).bytes);
    h.base_register_flags[5] = 1;
    assert(!Memory(h, 5).bytes);
    h.base_register_flags[5] = 0;
    h.base_register_sizes[5] = 0x81000;
    assert(!Memory(h, 5).bytes);
    auto absent = Inspect<PCI,Boot>(p, 0xffff, nullptr);
    assert(!absent.memoryEnabled && !absent.masterEnabled && !absent.bootInBar0);
    p.vendor_id = 0x1234;
    p.device_id = 0x1111;
    assert(Supported(p));
}
""")
            subprocess.run([binary], check=True)
