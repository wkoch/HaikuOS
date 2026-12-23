import unittest

from tools import check_video, firefox_playback as fp, vulkan_video, webrender


def listing(count=300):
    rows = [f'0,{i},{i},1,3110400,{i:032x}' for i in range(count)]
    return '#dimensions 0: 1920x1080\n#tb 0: 1/60\n' + '\n'.join(rows) + '\n'


class Frames(unittest.TestCase):
    def test_valid(self):
        hashes = check_video.frames(listing())
        self.assertEqual(len(hashes), 300)
        self.assertEqual(hashes[1], f'{1:032x}')

    def test_invalid(self):
        good = listing()
        for bad in (listing(299), good.replace('1920x1080', '1280x720'), good.replace('1/60', '1/30'),
                    good.replace(',3110400,', ',3110401,', 1), good.replace(f'{5:032x}', 'zz'),
                    good.replace('0,7,7,1', '0,8,7,1')):
            with self.assertRaises(ValueError):
                check_video.frames(bad)


class CompositionCRC(unittest.TestCase):
    def test_deterministic_and_sensitive(self):
        flat = bytes([16]*1920*1080 + [128]*1920*540)
        first = check_video.composition_crc(flat, 0)
        self.assertEqual(first, check_video.composition_crc(flat, 0))
        self.assertNotEqual(first, check_video.composition_crc(flat, 1))
        bright = bytes([235]*1920*1080 + [128]*1920*540)
        self.assertNotEqual(first, check_video.composition_crc(bright, 0))


class Slices(unittest.TestCase):
    def test_rejects_unknown_stream(self):
        with self.assertRaises(ValueError):
            vulkan_video.slices(b'\0\0\0\1\x65abc')

    def test_real_sample(self):
        from pathlib import Path
        sample = Path('video/scroll.h264')
        if not sample.exists():
            self.skipTest('amostra ausente')
        result = vulkan_video.slices(sample.read_bytes())
        self.assertTrue(result)
        self.assertTrue(all(s.startswith(b'\0\0\1') for s in result))


class WebRenderVerify(unittest.TestCase):
    def trace(self, count=3, direct=True, copy=True):
        route = 'nb_objects=1, nb_layers=2, direct export' if direct else 'nb_objects=1, nb_layers=2, copy'
        lines = ['Vulkan FFmpeg init successful']
        for i in range(count):
            lines.append(f'[VULKAN] DRM descriptor: {route}')
            lines.append(f'[RDD 1: Foo]: D/Dmabuf x DMABufSurfaceYUV::Serialize() UID {i}')
            lines.append(f'[Parent 2: Compositor]: D/Dmabuf x DMABufSurfaceYUV::ImportSurfaceDescriptor() UID {i}')
            if direct and copy:
                lines.append(f'[RDD 1: Foo]: D/Dmabuf x DMABufSurfaceYUV::UpdateYUVData() UID {i} copy 0')
            for plane in (0, 1):
                lines.append(f'[Parent 2: Renderer]: D/Dmabuf x DMABufSurfaceYUV::CreateTexture() UID {i} plane {plane}')
        return '\n'.join(lines) + '\n'

    def test_direct_and_copy(self):
        self.assertEqual(webrender.verify(self.trace(), True, 3), 3)
        copy = self.trace(direct=False).replace('copy 0', '')
        self.assertEqual(webrender.verify(copy, False, 3), 3)

    def test_failures(self):
        good = self.trace()
        bad = {
            'init': good.replace('Vulkan FFmpeg init successful', ''),
            'count': self.trace(2),
            'route': self.trace(direct=False),
            'intermediate': good + 'probook_transfer direct\n',
            'serialize': good.replace('Serialize() UID 1', 'Serialize() UID 9'),
            'nocopy': good.replace(' copy 0', ''),
            'texture': good.replace('plane 1', 'plane 0'),
        }
        for name, trace in bad.items():
            with self.subTest(name), self.assertRaises(ValueError):
                webrender.verify(trace, True, 3)


class PlaybackShared(unittest.TestCase):
    def trace(self, extra=''):
        return ('probook_output single\n'*300 + 'Create a video data from a shmem image=1\n'*300 + extra)

    def test_scratch_and_transfers(self):
        self.assertIsNone(fp.verify_shared(self.trace('probook_scratch 1036800\n')))
        with self.assertRaises(ValueError):
            fp.verify_shared(self.trace())
        with self.assertRaises(ValueError):
            fp.verify_shared(self.trace('probook_scratch 1\nprobook_scratch 1\n'))
        mixed = 'probook_transfer direct\n'*100 + 'probook_transfer staged\n'*200
        self.assertEqual(fp.verify_shared(self.trace(mixed)), (100, 200))
        with self.assertRaises(ValueError):
            fp.verify_shared(self.trace('probook_transfer direct\n'*299))
        with self.assertRaises(ValueError):
            fp.verify_shared(self.trace('probook_transfer direct\n'*300 + 'probook_scratch 1\n'))
        with self.assertRaises(ValueError):
            fp.verify_shared(self.trace(), require_gpu=True)
        with self.assertRaises(ValueError):
            fp.verify_shared('')


if __name__ == '__main__':
    unittest.main()
