"""Exercise the prepared Haiku I2C transaction and HID parser on the host."""
import argparse
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def check(kit, sanitize=False):
    with tempfile.TemporaryDirectory() as tmp:
        tmp = Path(tmp)
        source = (kit / 'pch/pch_i2c.cpp').read_text()
        start = source.index('static status_t\nexec_command(')
        end = source.index('\n}', start) + 2
        (tmp / 'exec_command.inc').write_text(source[start:end])
        header = (kit / 'sim/i2c.h').read_text()
        ops = header[header.index('typedef uint16 i2c_addr;'):header.index('// bus/device handle')]
        (tmp / 'operations.inc').write_text(ops)
        flags = ['-g', '-O1', '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                 '-fno-omit-frame-pointer'] if sanitize else []
        controller = ['-DPROBOOK_PERSISTENT_CV'] if 'bus->wait_read.Add(' in source else []
        subprocess.run(['g++', *flags, *controller, '-std=c++17', '-Wall', '-Werror', '-I', tmp, '-I', kit,
                        '-I', kit / 'pch', ROOT / 'tests/pch_sim.cpp', '-o', tmp / 'pch'], check=True)
        subprocess.run([tmp / 'pch'], timeout=10, check=True)

        for name, path, method in [('schedule', 'i2c_hid/HIDDevice.cpp', 'HIDDevice::MaybeScheduleTransfer'),
                                   ('wait', 'hid_shared/HIDReport.cpp', 'HIDReport::WaitForReport')]:
            source = (kit / path).read_text()
            start = source.index('status_t\n' + method + '(')
            end = source.index('\n}', start) + 2
            if name == 'wait':
                end = source.index('\n}', source.index('void\nHIDReport::DoneProcessing(', end)) + 2
            (tmp / f'{name}.inc').write_text(source[start:end])
        subprocess.run(['g++', *flags, '-std=c++17', '-Wall', '-Werror', '-I', tmp, '-I', kit,
                        ROOT / 'tests/wait_sim.cpp', '-o', tmp / 'wait'], check=True)
        subprocess.run([tmp / 'wait'], timeout=10, check=True)

        header = (kit / 'sim/input.h').read_text()
        end = header.index('} tablet_movement;') + len('} tablet_movement;')
        (tmp / 'keyboard_mouse_driver.h').write_text(header[header.rindex('typedef struct {', 0, end):end])
        hid = kit / 'hid_shared'
        sources = [hid / f'HID{name}.cpp' for name in ('Parser', 'Collection', 'Report', 'ReportItem')]
        subprocess.run(['g++', *flags, '-std=gnu++17', '-DUSERLAND_HID', '-include', 'SupportDefs.h',
                        '-I', tmp, '-I', ROOT / 'tests/hid', '-I', kit / 'sim', '-I', hid, '-I', kit,
                        ROOT / 'tests/hid_sim.cpp', *sources, '-o', tmp / 'hid'], check=True)
        subprocess.run([tmp / 'hid'], timeout=10, check=True)

        # Contacts to gestures, through Haiku's parser and its mouse add-on.
        header = (kit / 'sim/input.h').read_text()
        types = header[header.index('#define B_EDGE_MOTION_DISABLED'):header.index('#endif\t// _KB_MOUSE')]
        mouse = header[:header.index('} mouse_movement;') + len('} mouse_movement;')]
        (tmp / 'pad').mkdir()
        (tmp / 'pad/keyboard_mouse_driver.h').write_text(
            '#pragma once\n#include <SupportDefs.h>\n' + mouse[mouse.rindex('typedef struct {'):]
            + '\n' + types)
        taps = ['-DPROBOOK_NATIVE_TAPS'] if 'fTapFingers' in (kit / 'sim/movement_maker.h').read_text() else []
        subprocess.run(['g++', *flags, *taps, '-std=gnu++17', '-DUSERLAND_HID', '-include', 'SupportDefs.h',
                        '-I', tmp / 'pad', '-I', ROOT / 'tests/touchpad', '-I', ROOT / 'tests/hid',
                        '-I', kit / 'sim', '-I', hid, '-I', kit, ROOT / 'tests/touchpad_sim.cpp',
                        kit / 'sim/movement_maker.cpp', *sources, '-o', tmp / 'touchpad'], check=True)
        subprocess.run([tmp / 'touchpad'], timeout=10, check=True)

        # Round-trip HIDWriter -> HIDParser and the remaining hid_shared files.
        writerSources = [hid / f'HID{name}.cpp' for name in ('Writer', 'Parser', 'Collection',
                                                              'Report', 'ReportItem')]
        subprocess.run(['g++', *flags, '-std=gnu++17', '-DUSERLAND_HID',
                        '-include', 'SupportDefs.h', '-I', ROOT / 'tests/hid', '-I', kit / 'sim',
                        '-I', hid, '-I', kit, ROOT / 'tests/hid_writer.cpp', *writerSources,
                        '-o', tmp / 'hidwriter'], check=True)
        subprocess.run([tmp / 'hidwriter'], timeout=10, check=True)

        subprocess.run(['g++', *flags, '-std=gnu++17', '-DUSERLAND_HID',
                        '-I', ROOT / 'tests/haiku', '-I', kit / 'sim', '-I', hid,
                        ROOT / 'tests/device_list.cpp', hid / 'DeviceList.cpp',
                        '-o', tmp / 'devicelist'], check=True)
        subprocess.run([tmp / 'devicelist'], timeout=10, check=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--sanitize', action='store_true', help='Run controller and HID tests under ASan and UBSan')
    check(ROOT / 'out/kit', parser.parse_args().sanitize)
