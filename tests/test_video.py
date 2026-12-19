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
