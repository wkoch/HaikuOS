import json
from pathlib import Path
import tempfile
import unittest
from tools import check_video, radeon_lab, radv, vulkan_video


class VulkanVideo(unittest.TestCase):
    def test_vector(self):
        data = vulkan_video.STREAM.read_bytes()
        frames = vulkan_video.slices(data)
        self.assertEqual([frame[3] & 31 for frame in frames], [5, 1, 1, 1])
        self.assertEqual(len(frames), len(set(vulkan_video.CRC)))
        self.assertEqual(len(frames), len(set(vulkan_video.COMPOSE)))
        self.assertTrue(all(len(frame) < 65536 for frame in frames))
        with self.assertRaises(ValueError):
            vulkan_video.slices(data[:-1])

    def test_timing(self):
        rows = ['#dimensions 0: 1920x1080', '#tb 0: 1/60']
        rows.extend(f'0,{i},{i},1,3110400,{i:032x}' for i in range(300))
        clip = '\n'.join(rows)
        self.assertEqual(len(check_video.frames(clip)), 300)
        for bad in (clip.replace('1/60','1/30'), clip.replace('299,299','298,298'),
                    clip.replace('3110400','1234'), '\n'.join(rows[:-1])):
            with self.assertRaises(ValueError):
                check_video.frames(bad)

    def test_disabled_codec(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp)
            (path/'build').mkdir()
            (path/'build/compile_commands.json').write_text(json.dumps([{
                'file': 'src/amd/vulkan/radv_physical_device.c',
                'command': 'cc -DVIDEO_CODEC_H264DEC=0 -DVIDEO_CODEC_H265DEC=1 '
                           '-DVIDEO_CODEC_VP9DEC=1 -DVIDEO_CODEC_AV1DEC=1'
            }]))
            with self.assertRaisesRegex(ValueError,'codecs'):
                radv.stage(path,path/'target')
            self.assertFalse((path/'target').exists())

    def test_report(self):
        prefix = ('sdma_library ok\nsdma_render unavailable submitted=0\nsdma_exit 77\n'
                  'video_library ok\n')
        ok = (prefix + 'video_device 1636\nvideo_decode h264 1920x1080 idr=1 p=3 nv12_crc=ok\n'
              'video_exit 0\nLAB_REPORT\n')
        self.assertIn('4 quadros', radeon_lab.read_report(ok)[-1])
        caps_ok = (prefix + 'video_device 1636\nvideo_caps h264=1 h265=1 vp9=1 av1=0\n'
                   'video_device 1636\nvideo_decode h264 1920x1080 idr=1 p=3 nv12_crc=ok\n'
                   'video_exit 0\nLAB_REPORT\n')
        caps_rows = radeon_lab.read_report(caps_ok)
        self.assertTrue(any('H.264, H.265, VP9' in row and 'AV1' not in row for row in caps_rows))
        caps_none = (prefix + 'video_device 1636\nvideo_caps h264=0 h265=0 vp9=0 av1=0\n'
                     'video_decode unavailable\nvideo_exit 77\nLAB_REPORT\n')
        self.assertTrue(any('expostos: nenhum' in row for row in radeon_lab.read_report(caps_none)))
        no_gpu = prefix + 'video_caps unavailable\nvideo_decode unavailable\nvideo_exit 77\nLAB_REPORT\n'
        self.assertIn('indisponível',radeon_lab.read_report(no_gpu)[-1])
        self.assertTrue(any('Capacidades Vulkan Video indisponíveis' in row for row in radeon_lab.read_report(no_gpu)))
        for bad in (ok.replace('1636','7550'), ok.replace('video_device 1636\n',''),
                    ok.replace('p=3','p=2'), ok.replace('crc=ok','crc=failed'),
                    ok.replace('video_exit 0','video_exit 0\nvideo_exit 77'),
                    no_gpu.replace('video_exit 77','video_exit 0'),
                    caps_ok.replace('av1=0', 'av1=2'),
                    caps_ok.replace('video_device 1636\nvideo_caps', 'video_caps'),
                    caps_ok.replace('video_caps h264=1 h265=1 vp9=1 av1=0', 'video_caps unavailable'),
                    caps_ok.replace('video_caps h264=1 h265=1 vp9=1 av1=0', 'video_caps h264=0 h265=1 vp9=1 av1=0'),
                    caps_ok.replace('video_caps h264=1 h265=1 vp9=1 av1=0\n',
                                    'video_caps h264=1 h265=1 vp9=1 av1=0\nvideo_caps unavailable\n'),
                    caps_ok.replace('video_device 1636\nvideo_decode',
                                    'video_device 1636\nvideo_device 1636\nvideo_decode'),
                    caps_none.replace('video_device 1636\n', '')):
            with self.assertRaises(ValueError, msg=repr(bad)):
                radeon_lab.read_report(bad)

    def test_independent_probes(self):
        prefix = ('sdma_library ok\nsdma_render unavailable submitted=0\nsdma_exit 77\n'
                  'video_library ok\n')
        caps = 'video_caps_device 1636\nvideo_caps h264=1 h265=1 vp9=1 av1=0\nvideo_caps_exit 0\n'
        decode = ('video_device 1636\nvideo_decode h264 1920x1080 idr=1 p=3 nv12_crc=ok\n'
                  'video_exit 0\nLAB_REPORT\n')
        unavailable = 'video_decode unavailable\nvideo_exit 77\nLAB_REPORT\n'
        failed = 'video_caps failed\nvideo_caps_exit 1\n'
        ok = prefix + caps + decode
        self.assertIn('4 quadros', radeon_lab.read_report(ok)[-1])
        self.assertIn('indisponível', radeon_lab.read_report(prefix + caps + unavailable)[-1])
        rows = radeon_lab.read_report(prefix + failed + 'video_device 1636\n' + unavailable)
        self.assertTrue(any('Falha ao consultar' in row for row in rows))
        for bad in (ok.replace('h264=1','h264=0'), ok.replace('video_library ok','video_library unavailable'),
                    ok.replace('video_caps_exit 0','video_caps_exit 77'),
                    prefix + 'video_caps_device 1636\n' + caps + decode,
                    prefix + 'video_caps_device 1636\nvideo_caps unavailable\nvideo_caps_exit 0\n' + decode,
                    prefix + caps + 'video_device 1636\n' + decode,
                    prefix + failed.replace('exit 1','exit 77') + unavailable):
            with self.assertRaises(ValueError, msg=repr(bad)):
                radeon_lab.read_report(bad)

    def test_composition(self):
        prefix = ('sdma_library ok\nsdma_render unavailable submitted=0\nsdma_exit 77\n'
                  'video_library ok\nvideo_decode unavailable\nvideo_exit 77\n')
        valid = (prefix + 'compose_device 1636\ncompose_result h264 1920x1080 frames=4 rgba=ok '
                 'readback=4320\ncompose_exit 0\nLAB_REPORT\n')
        self.assertIn('4320 bytes', radeon_lab.read_report(valid)[-1])
        missing = prefix + 'compose_result unavailable\ncompose_exit 77\nLAB_REPORT\n'
        self.assertIn('indisponível', radeon_lab.read_report(missing)[-1])
        for bad in (valid.replace('1636','7550'), valid.replace('4320','8294400'),
                    valid.replace('compose_device 1636\n',''), valid.replace('exit 0','exit 77'),
                    missing.replace('compose_exit 77','compose_exit 0')):
            with self.assertRaises(ValueError):
                radeon_lab.read_report(bad)

    def test_browser_playback(self):
        from tools.firefox_playback import validate
        quality = dict(width=1920, height=1080, ms=5000, total=300, dropped=1, bright=True, dark=True)
        frame = 'probook_ffmpeg h264 vulkan 1920x1080 yuv420p\n'
        self.assertEqual(validate(quality, frame * 300), 1)
        for trace in (frame * 299, frame * 301, (frame * 300).replace('vulkan','software',1)):
            with self.assertRaises(ValueError):
                validate(quality, trace)
        for field, value in [('ms',4990), ('total',298), ('dropped',300), ('bright',False), ('dark',False)]:
            with self.assertRaises(ValueError):
                validate({**quality, field:value}, frame * 300)

    def test_shared_images_and_scratch(self):
        from tools.firefox_playback import verify_shared
        shared = 'probook_output single\nV/FFmpegVideo Create a video data from a shmem image=0x1\n'
        scratch = 'probook_scratch 1036800\n'
        trace = scratch + shared*300
        verify_shared(trace)
        gpu = 'probook_transfer direct\n'
        self.assertEqual(verify_shared((gpu + shared)*300, require_gpu=True), (300,0))
        staged = 'probook_transfer staged\n'
        self.assertEqual(verify_shared((staged + shared)*300, require_gpu=True), (0,300))
        self.assertEqual(verify_shared(gpu*40 + staged*260 + shared*300, require_gpu=True), (40,260))
        for bad in (trace, shared*300 + gpu*299, shared*300 + gpu*300 + scratch,
                    shared*300 + (gpu*300).replace('direct','unknown',1)):
            with self.assertRaises(ValueError):
                verify_shared(bad, require_gpu=True)
        for bad in (shared*300, trace + scratch, trace.replace('single','planes',1),
                    trace.replace('shmem','copied',1), trace.replace('1036800','32')):
            with self.assertRaises(ValueError):
                verify_shared(bad)

    def test_vp9_trace_requires_the_private_decoder(self):
        from tools.firefox_playback import validate
        quality = dict(width=1920, height=1080, ms=5000, total=300, dropped=0, bright=True, dark=True)
        trace = 'probook_ffmpeg vp9 vulkan 1920x1080 yuv420p\n'*300
        self.assertEqual(validate(quality,trace,'vp9'),0)
        for bad in ('', trace.replace('vp9','h264'), trace.replace('vulkan','software')):
            with self.assertRaises(ValueError):
                validate(quality,bad,'vp9')

    def test_native_gecko(self):
        from tools.firefox_playback import validate
        quality = dict(width=1920, height=1080, ms=5000, total=300, dropped=1, bright=True, dark=True)
        trace = 'probook_ffmpeg vp9 gecko 1920x1080 vulkan\n'*300
        self.assertEqual(validate(quality, trace, 'vp9', True), 1)
        for bad in (trace.replace('gecko 1920x1080 vulkan', 'vulkan 1920x1080 yuv420p', 1),
                    trace.replace('vp9', 'h264', 1), trace.split('\n', 1)[1]):
            with self.assertRaises(ValueError):
                validate(quality, bad, 'vp9', True)

    def test_webrender_surface_lifetime(self):
        from tools.webrender import verify
        trace = 'Vulkan FFmpeg init successful\n'
        for i in range(300):
            uid = i % 5
            trace += (
                '[VULKAN] DRM descriptor: nb_objects=1, nb_layers=2, direct export\n'
                f'[RDD 42: #1]: D/Dmabuf [abc]: DMABufSurfaceYUV::UpdateYUVData() UID {uid} copy 0\n'
                f'[RDD 42: #1]: D/Dmabuf [abc]: DMABufSurfaceYUV::Serialize() UID {uid}\n'
                f'[Parent 33: Compositor]: D/Dmabuf [def]: DMABufSurfaceYUV::ImportSurfaceDescriptor() UID {uid}\n')
            if i > 1:
                for plane in (0, 1):
                    trace += (f'[Parent 33: Renderer]: D/Dmabuf [def]: DMABufSurfaceYUV::CreateTexture() '
                              f'UID {uid} plane {plane}\n')
        self.assertEqual(verify(trace, True), 298)
        control = trace.replace('direct export', 'copy')
        self.assertEqual(verify(control, False), 298)
        for bad in (control, trace.replace('copy 0', 'copy 1', 1),
                    trace.replace('nb_layers=2', 'nb_layers=1', 1),
                    trace.replace('Serialize() UID 3', 'Serialize() UID 4', 1),
                    trace.replace('plane 0', 'plane 1', 1),
                    trace.replace('UID 2 plane', 'UID 9 plane', 2),
                    trace + 'probook_transfer staged\n', trace + 'shmem image=0x55\n',
                    trace + 'DMA_BUF_IOCTL_IMPORT_SYNC_FILE failed\n'):
            with self.assertRaises(ValueError):
                verify(bad, True)

    def test_gecko_adaptive_resolution(self):
        from tools.firefox_playback import validate
        sizes = ['640x360', '1280x720', '640x360']
        quality = dict(width=640, height=360, ms=3000, total=90, dropped=1,
                       bright=True, dark=True, sizes=sizes)
        trace = ''.join(f'probook_ffmpeg vp9 gecko {size} vulkan\n'*30 for size in sizes)
        self.assertEqual(validate(quality, trace, 'vp9', True, sizes), 1)
        for report, log in ((dict(quality, sizes=sizes[:1]), trace),
                            (quality, trace.replace('1280x720', '640x360', 1)),
                            (dict(quality, ms=2990), trace), (dict(quality, total=89), trace)):
            with self.assertRaises(ValueError):
                validate(report, log, 'vp9', True, sizes)
