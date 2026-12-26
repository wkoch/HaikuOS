from pathlib import Path
import subprocess
import tempfile
import unittest
from tools import efficiency as e


class Efficiency(unittest.TestCase):
    def test_native(self):
        with tempfile.TemporaryDirectory() as tmp:
            for compiler, source, flags in [('cc','firefox_unpack.c',['-std=c11','-Ivideo/firefox']),
                                            ('cc','adaptive.c',['-std=c11','-Ivideo/firefox']),
                                            ('g++','efficiency.cpp',['-std=c++17','-Inative'])]:
                exe = Path(tmp)/'test'
                subprocess.run([compiler,*flags,'-Wall','-Wextra','-Werror','-O1',
                                '-fsanitize=address,undefined','-fno-sanitize-recover=all',
                                'tests/'+source,'-o',exe],check=True)
                subprocess.run([exe],check=True)

    def test_transport(self):
        with tempfile.TemporaryDirectory() as tmp:
            headers = Path(tmp)/'libavutil'
            headers.mkdir()
            (headers/'ProBookWire.h').symlink_to(Path('video/firefox/ProBookWire.h').resolve())
            exe = Path(tmp)/'test'
            subprocess.run(['g++','-std=c++17','-Ivideo/firefox','-I'+tmp,
                            '-Wall','-Wextra','-Werror','-O1','-fsanitize=address,undefined',
                            '-fno-sanitize-recover=all','tests/surface_ipc.cpp','-o',exe],check=True)
            result = subprocess.run([exe],check=True, capture_output=True, timeout=30)
            self.assertEqual(result.stdout, b'surface_ipc messages=128 descriptors=128 split=32 reuse=64\n')
            self.assertEqual(result.stderr.count(b'Surface IPC failed'), 6)

    def test_playback_phases(self):
        report = dict(ms=5000, total=300, dropped=5, steady_p99_ms=20)
        split = e.phases(dict(report, startup=[1017, 62, 4]))
        self.assertEqual(split, dict(startup_ms=1017, startup_frames=62, startup_dropped=4,
                                     steady_frames=238, steady_dropped=1))
        for boundary in (None, [], [500, 25, 2], [1000, 50, 8], [1000, 300, 3],
                         [1200, 299, 1], [5000, 250, 5], [1000, -1, 0]):
            with self.assertRaises(ValueError):
                e.phases(dict(report, startup=boundary))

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
        trace = ('probook_unpack host\nprobook_cost cpu wall_us=1500 cpu_us=200\nprobook_output single\n'
                 'probook_cost gpu wall_us=350 cpu_us=90\nprobook_output single\n'
                 'probook_transfer direct\nprobook_views new\nprobook_choice gpu gpu_us=350/90 cpu_us=1500/200\n')
        info = e.choices(trace, 2)
        planes = trace.replace('output single', 'output planes')
        self.assertEqual(e.choices(planes, 2, separate=True), info)
        with self.assertRaises(ValueError):
            e.choices(planes, 2)
        with self.assertRaises(ValueError):
            e.choices(planes + 'probook_output single\n', 2, separate=True)
        self.assertEqual(info['transfer_p99_us'],1500)
        self.assertEqual(info['transfer_cpu_us'],290)
        self.assertEqual(info['view_pairs_created'], 1)
        self.assertEqual(info['direct_frames'], 1)
        for bad in (trace.replace('views new','views unknown'),trace+'probook_views reuse\n',
                    trace.replace('choice','unknown'), trace.replace('gpu wall','cpu wall'),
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
        power = 'energia frio\namd_pstates ativo\n'
        self.assertEqual(list(efficiency_status(power + report))[:2],
                         ['Agendador  economia de energia', 'AMD P-States  observado no log'])
        self.assertFalse(list(efficiency_status(power * 2)))
        self.assertFalse(list(efficiency_status('energia frio PRIVATE\namd_pstates ativo PRIVATE')))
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

    def test_continuous_vp9(self):
        from tools.firefox_playback import validate
        report = dict(width=1920, height=1080, ms=60000, total=3600, after42=42017,
                      dropped=3, bright=True, dark=True)
        trace = 'probook_ffmpeg vp9 gecko 1920x1080 vulkan\n'*3600
        self.assertEqual(validate(report, trace, 'vp9', native=True, minute=True), 3)
        for change in ({'ms':42000}, {'after42':None}, {'after42':41999}, {'total':3599}):
            with self.assertRaises(ValueError):
                validate(dict(report, **change), trace, 'vp9', native=True, minute=True)
        with self.assertRaises(ValueError):
            validate(report, trace.replace('gecko','software',1), 'vp9', native=True, minute=True)

    def test_minute_report(self):
        a = dict(clip='vp9-minute', route='direct', total=3600, dropped=2, ms=60000,
                 after42=42017, checksum=12, texture_pairs=3598, startup_frames=60,
                 startup_dropped=1, steady_frames=3540, steady_dropped=1, sample_s=60)
        b = dict(a, route='copy')
        self.assertEqual(e.summary([a,b])['direct']['steady_frames'], 3540)
        for change in ({'texture_pairs':0}, {'texture_pairs':3601}, {'after42':True},
                       {'after42':41999}, {'ms':5000}):
            with self.assertRaises(ValueError):
                e.summary([dict(a, **change),dict(b, **change)])

    def test_paired_summary(self):
        a = dict(clip='vp9', route='copy', total=300, dropped=5, ms=5000, checksum=66,
                 startup_frames=60, startup_dropped=4, steady_frames=240, steady_dropped=1,
                 sample_s=5, session_cpu_ms=3500, gpu_w=24)
        b = dict(a, route='direct', gpu_w=None)
        c = dict(a, trial=2, sample_s=4, session_cpu_ms=1000, gpu_w=33)
        d = dict(c, route='direct', session_cpu_ms=None)
        summary = e.summary([a,b,d,c])
        self.assertEqual(summary['copy']['cpu_ms_s'],500)
        self.assertEqual(summary['copy']['gpu_w'],28)
        self.assertEqual(summary['direct']['steady_dropped'],2)
        self.assertIsNone(summary['direct']['cpu_ms_s'])
        self.assertIsNone(summary['direct']['gpu_w'])
        for rows in ([a], [a,b,b], [a,d], [a,dict(b,checksum=0)], [a,dict(b,steady_frames=1)]):
            with self.assertRaises(ValueError):
                e.summary(rows)

    def test_bridge_traces(self):
        trace = 'probook_bridge import\nprobook_bridge reuse\n'
        self.assertEqual(e.bridge_counts(trace, 2), dict(surface_imports=1, surface_reuses=1))
        for bad in (trace + 'probook_bridge fallback\n', trace.replace('reuse', 'import'),
                    'probook_bridge reuse\nprobook_bridge import\n', ''):
            with self.assertRaises(ValueError):
                e.bridge_counts(bad, 2)

    def test_summary_transfers(self):
        a = dict(clip='vp9', route='software', total=10, dropped=0, ms=500, checksum=33,
                 startup_frames=2, startup_dropped=0, steady_frames=8, steady_dropped=0)
        b = dict(a, route='adaptive', gpu_frames=7, cpu_frames=3, direct_frames=6,
                 staged_frames=1, view_pairs_created=2, view_pairs_reused=5,
                 cpu_host_frames=1, cpu_staged_frames=2)
        c = dict(b, route='bridge', surface_imports=3, surface_reuses=7, cpu_import_skips=1)
        self.assertEqual(e.summary([a,b],[c])['bridge']['surface_reuses'], 7)
        for bad in (dict(c, surface_reuses=6), dict(c, cpu_import_skips=3),
                    dict(c, checksum=0), dict(c, surface_imports=True)):
            with self.assertRaises(ValueError):
                e.summary([a,b],[bad])
        result = e.summary([a,b])['adaptive']
        self.assertEqual(result['view_pairs_reused'], 5)
        for k in ('cpu_frames','gpu_frames','direct_frames','view_pairs_created','cpu_staged_frames'):
            with self.assertRaises(ValueError):
                e.summary([a,dict(b, **{k:b[k]+1})])
        del b['cpu_host_frames']
        with self.assertRaises(ValueError):
            e.summary([a,b])

    def test_summary_rejects_invalid_samples_and_preserves_missing_sensors(self):
        a = dict(clip='vp9', route='copy', total=10, dropped=1, ms=1000, checksum=2,
                 startup_frames=2, startup_dropped=0, steady_frames=8, steady_dropped=1,
                 sample_s=1.0, session_cpu_ms=10, gpu_w=None)
        b = dict(a, route='direct')
        for bad in (dict(a, trial=False), dict(a, trial=[]), dict(a, total=True), dict(a, dropped=11), dict(a, sample_s=float('nan')),
                    dict(a, session_cpu_ms=float('inf')), dict(a, gpu_w=-1),
                    {k:v for k,v in a.items() if k != 'checksum'}, None):
            with self.assertRaises(ValueError):
                e.summary([bad, b])
        self.assertIsNone(e.summary([a, b])['copy']['gpu_w'])
