"""Compile the Haiku-side tools on the host against stand-ins for the OS Kit."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
STUBS = ROOT / 'tests' / 'haiku'
NATIVE = ROOT / 'native'
KIT = ROOT / 'out' / 'kit'


def build(tool: str, stub: str) -> Path:
    tmp = Path(tempfile.mkdtemp())
    binary = tmp / tool
    subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-O1',
                    '-I', STUBS, '-I', NATIVE, '-I', KIT,
                    NATIVE / f'{tool}.cpp', STUBS / stub, '-ldl', '-o', binary],
                   check=True)
    return binary


class Efficiency(unittest.TestCase):
    @unittest.skipUnless(shutil.which('g++'), 'Teste de C++ requer g++')
    def test_battery_and_thermal(self):
        binary = build('Efficiency', 'efficiency_stub.cpp')
        with tempfile.TemporaryDirectory() as tmp:
            for mode, expect in {
                '1': 'battery_w=11.400 battery_j=22.800',
                '2': 'amd_peak_c=na battery_valid_s=0.000 battery_w=na',
                '4': 'amd_peak_c=45.500 battery_valid_s=0.000 battery_w=na',
                '5': 'amd_peak_c=45.500 battery_valid_s=2.000 battery_w=11.400',
                '7': 'amd_peak_c=45.500 battery_valid_s=2.000 battery_w=11.400',
            }.items():
                with self.subTest(mode=mode):
                    out = subprocess.run([binary, '2'], env={'EFF_MODE': mode},
                                         check=True, capture_output=True, text=True, timeout=10)
                    self.assertTrue(out.stdout.startswith('efficiency '))
                    self.assertIn(expect, out.stdout)
            out = subprocess.run([binary, '2'], env={'EFF_MODE': '0'}, check=True,
                                 capture_output=True, text=True, timeout=10)
            self.assertIn('battery_valid_s=0.000 battery_w=na battery_j=na', out.stdout)
            for bad in (['0'], ['abc'], ['100', '2']):
                with self.subTest(args=bad):
                    self.assertEqual(subprocess.run([binary, *bad],
                        capture_output=True, timeout=10).returncode, 2)
    @unittest.skipUnless(shutil.which('g++'), 'Teste de C++ requer g++')
    def test_defaults_to_one_second(self):
        binary = build('Efficiency', 'efficiency_stub.cpp')
        with tempfile.TemporaryDirectory():
            out = subprocess.run([binary], env={'EFF_MODE': '0'}, check=True,
                                 capture_output=True, text=True, timeout=10)
            self.assertIn('elapsed_s=1.000', out.stdout)


class InputStats(unittest.TestCase):
    @unittest.skipUnless(shutil.which('g++'), 'Teste de C++ requer g++')
    def test_devices_and_bluetooth(self):
        binary = build('InputStats', 'input_stub.cpp')
        def run(mode):
            return subprocess.run([binary], env={'IN_MODE': mode}, check=True,
                                  capture_output=True, text=True, timeout=10).stdout
        self.assertIn('bluetooth_server running', run('0'))
        self.assertEqual(len(run('0').splitlines()), 1)
        out = run('1')
        self.assertIn('bluetooth_server running', out)
        self.assertIn('ELAN /dev/input/mouse/i2c/0 04f3:312c reads=3', out)
        self.assertIn('ELAN-touch /dev/input/mouse/i2c/0 04f3:312c slots=2 other_slot=1', out)
        self.assertIn('bluetooth_server not_observed', run('2'))
        self.assertIn('ELAN /dev/input/mouse/i2c/0 unavailable', run('3'))
        self.assertIn('ELAN /dev/input/mouse/i2c/0 unavailable', run('4'))
        self.assertNotIn('ELAN-touch', run('5'))
        self.assertEqual(run('6'), 'bluetooth_server running\n')
        self.assertNotIn('ELAN ', run('7'))
        self.assertIn('p95_upper_us=500000 p99_upper_us=500000', run('8'))


class AudioProbe(unittest.TestCase):
    @unittest.skipUnless(shutil.which('g++'), 'Teste de C++ requer g++')
    def test_modes(self):
        binary = build('AudioProbe', 'audio_stub.cpp')
        def run(mode, *args):
            return subprocess.run([binary, *args], env={'AP_MODE': mode}, check=True,
                                  capture_output=True, text=True, timeout=10).stdout
        self.assertIn('audio_input roster_error', run('1'))
        self.assertIn('audio_input default_error', run('2'))
        self.assertIn('audio_input query_error', run('3'))
        self.assertIn('audio_input no_free_output', run('4'))
        self.assertIn('audio_input init_error', run('10', '--test'))
        self.assertIn('audio_input init_error', run('12', '--test'))
        self.assertIn('audio_input connect_error', run('13', '--test'))
        self.assertIn('audio_input start_error', run('14', '--test'))
        self.assertIn('audio_input flat', run('0', '--test'))
        self.assertIn('audio_input signal', run('23', '--test'))
        self.assertIn('audio_input low', run('24', '--test'))
        self.assertIn('audio_input flat', run('25', '--test'))
        self.assertIn('audio_input signal', run('23', '--listen'))
        self.assertIn('audio_replay sent', run('23', '--listen'))
        self.assertIn('audio_replay skipped', run('25', '--listen'))
        self.assertIn('audio_input no_buffers', run('41', '--test'))
        self.assertIn('audio_input unknown_format', run('42', '--test'))
        self.assertIn('audio_input no_buffers', run('43', '--test'))
        self.assertIn('audio_input unknown_format', run('44', '--test'))
        self.assertIn('audio_input flat', run('20', '--test'))
        self.assertIn('audio_input flat', run('21', '--test'))
        self.assertIn('audio_input flat', run('22', '--test'))
        self.assertIn('audio_input flat', run('40', '--test'))
        self.assertIn('audio_output sent', run('0', '--tone'))
        self.assertIn('audio_output failed', run('30', '--tone'))
        self.assertIn('audio_output failed', run('31', '--tone'))
        self.assertIn('audio_input available channels=0 rate=0', run('0'))


class DrmProbe(unittest.TestCase):
    @unittest.skipUnless(shutil.which('g++'), 'Teste de C++ requer g++')
    def test_sdma_copy_against_mock_drm(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp)
            mock = tmp / 'libdrm_amdgpu.so.1'
            subprocess.run(['g++', '-shared', '-fPIC', '-std=c++17', '-I', NATIVE,
                            '-x', 'c++', STUBS / 'drm_mock.cpp', '-ldl', '-o', mock,
                            '-Wl,-soname,libdrm_amdgpu.so.1'], check=True)
            binary = tmp / 'probe'
            subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-O2',
                            '-I', NATIVE, NATIVE / 'DrmProbe.cpp', '-ldl', '-o', binary],
                           check=True)
            def run(args, expect_rc, *, env=None, output=None):
                base = {'LD_LIBRARY_PATH': str(tmp), 'LD_PRELOAD': str(mock)}
                if env:
                    base.update(env)
                result = subprocess.run([binary, *args], env=base, capture_output=True,
                                        text=True, timeout=30)
                self.assertEqual(result.returncode, expect_rc, result.stdout + result.stderr)
                if output:
                    self.assertIn(output, result.stdout)
            run(['--library'], 0, output='sdma_library ok')
            run(['--copy'], 0, output='sdma_copy width=1920 height=1080 full=8294400 '
                                 'partial=2048 fences=2 pixels=ok')
            run([], 0, output='sdma_render device=1636 version=4.0 start=256 size=256 supported=1')
            run(['--bad'], 2)
            # Unsupported device, bad alignment, no rings, and failure paths.
            run(['--copy'], 77, env={'DRM_MOCK_ASIC': '0x1234'},
                output='device=1234 version=4.0 start=256 size=256 supported=0')
            run(['--copy'], 0, env={'DRM_MOCK_ASIC': '0x7550', 'DRM_MOCK_MAJOR': '7'},
                output='sdma_copy width=1920 height=1080')
            run(['--copy'], 77, env={'DRM_MOCK_MAJOR': '7'}, output='supported=0')
            run(['--copy'], 77, env={'DRM_MOCK_SIZE': '0'}, output='supported=0')
            run(['--copy'], 77, env={'DRM_MOCK_RINGS': '0'}, output='supported=0')
            run(['--copy'], 77, env={'DRM_MOCK_START': '300'}, output='supported=0')
            run(['--copy'], 1, env={'DRM_MOCK_BO_FAIL': '1'}, output='sdma_copy failed')
            run(['--copy'], 1, env={'DRM_MOCK_MAP_FAIL': '1'}, output='sdma_copy failed')
            run(['--copy'], 1, env={'DRM_MOCK_SUBMIT_FAIL': '1'}, output='sdma_copy failed')
            run(['--copy'], 1, env={'DRM_MOCK_FENCE_TIMEOUT': '1'}, output='sdma_copy failed')


class RenoirDriver(unittest.TestCase):
    @unittest.skipUnless(shutil.which('g++'), 'Teste de C++ requer g++')
    def test_driver_discovery_and_ioctls(self):
        with tempfile.TemporaryDirectory() as tmp:
            binary = Path(tmp) / 'renoir'
            subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
                            '-Wno-missing-field-initializers', '-O1',
                            '-I', STUBS, '-I', NATIVE, '-I', KIT,
                            NATIVE / 'Renoir.cpp', STUBS / 'renoir_stub.cpp',
                            STUBS / 'renoir_main.cpp', '-ldl', '-o', binary], check=True)
            for mode in (0, 1, 2, 3, 4, 6, 0x10, 0x20, 0x40, 0x50):
                with self.subTest(mode=mode):
                    result = subprocess.run([binary, str(mode)],
                                            env={'RENOIR_MODE': str(mode)},
                                            check=False, capture_output=True,
                                            text=True, timeout=30)
                    self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
