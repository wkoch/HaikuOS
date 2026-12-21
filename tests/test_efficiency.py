from pathlib import Path
import subprocess
import tempfile
import unittest
from tools import efficiency as e


class Efficiency(unittest.TestCase):
    def test_native(self):
        with tempfile.TemporaryDirectory() as tmp:
            for compiler, source, flags in [('cc','adaptive.c',['-std=c11','-Ivideo/firefox']),
                                            ('g++','efficiency.cpp',['-std=c++17','-Inative'])]:
                exe = Path(tmp)/'test'
                subprocess.run([compiler,*flags,'-Wall','-Wextra','-Werror','-O1',
                                '-fsanitize=address,undefined','-fno-sanitize-recover=all',
                                'tests/'+source,'-o',exe],check=True)
                subprocess.run([exe],check=True)

    def test_sensors(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            gpu = root/'renderD128/device'
            hw = gpu/'hwmon/hwmon0'
            hw.mkdir(parents=True)
            self.assertFalse(e.sensors(root))
            (gpu/'vendor').write_text('0x1002')
            (gpu/'gpu_busy_percent').write_text('34')
            (gpu/'mem_busy_percent').write_text('65535')
            (gpu/'vcn_busy_percent').write_text('unavailable')
            (hw/'temp1_input').write_text('50200')
            (hw/'power1_average').write_text('12500000')
            self.assertEqual(e.sensors(root),dict(gpu_pct=34,gpu_w=12.5,gpu_c=50.2))
            other = root/'renderD129/device'
            other.mkdir(parents=True)
            (other/'vendor').write_text('0x1002')
            self.assertFalse(e.sensors(root))

    def test_choices(self):
        trace = ('probook_cost cpu wall_us=1500 cpu_us=200\nprobook_output single\n'
                 'probook_cost gpu wall_us=350 cpu_us=90\nprobook_output single\n'
                 'probook_transfer direct\nprobook_choice gpu gpu_us=350/90 cpu_us=1500/200\n')
        info = e.choices(trace, 2)
        self.assertEqual(info['transfer_p99_us'],1500)
        self.assertEqual(info['transfer_cpu_us'],290)
        for bad in (trace.replace('choice','unknown'), trace.replace('gpu wall','cpu wall'),
                    trace.replace('direct','unknown'), trace+'probook_guard stall 640x360\n'):
            with self.assertRaises(ValueError):
                e.choices(bad,2)

    def test_unavailable(self):
        meter = e.PlaybackMeter()
        meter.samples = [(1,{}), (2,{})]
        self.assertIsNone(meter.report()['gpu_w'])
        self.assertIsNone(meter.report()['session_cpu_ms'])
        self.assertEqual(e.percentile(range(1,101),.95),95)

    def test_haiku_report(self):
        from tools.compare import efficiency_status, input_status
        report = ('efficiency elapsed_s=1.000 cpu_pct=18.500 used_mib=320.000 '
                  'amd_peak_c=54.200 battery_valid_s=1.000 battery_w=8.000 battery_j=8.000')
        self.assertIn('8.000 W', list(efficiency_status(report))[-1])
        self.assertIn('indisponível', list(efficiency_status(report.replace('8.000','na')))[-1])
        self.assertFalse(list(efficiency_status(report+' PRIVATE')))
        self.assertFalse(list(efficiency_status(report.replace('18.500','101.000'))))
        row = 'ELAN-bus /dev/input/mouse/i2c/0 04f3:312c p95_upper_us=2000 p99_upper_us=4000'
        self.assertEqual(list(input_status(row)), [row])
        self.assertFalse(list(input_status(row+' PRIVATE')))

    def test_browser_reference(self):
        from tools.firefox_playback import validate
        report = dict(width=1920, height=1080, ms=5000, total=300, dropped=0, bright=True, dark=True)
        trace = 'probook_ffmpeg h264 software 1920x1080 yuv420p\n'*300
        self.assertEqual(validate(report, trace, software=True), 0)
        with self.assertRaises(ValueError):
            validate(report, trace.replace('software', 'vulkan', 1), software=True)
