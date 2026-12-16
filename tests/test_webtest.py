import unittest

from tools.webtest import reader_idle, load_percent, check_video, check_texture, check_motion


class GuestMeter(unittest.TestCase):
    def test_average_across_virtual_cores(self):
        self.assertEqual(load_percent((1, 44, 2), (101, 94, 2)), 25)
        self.assertEqual(load_percent((1, 44, 4), (101, 444, 4)), 100)

    def test_reader_sample(self):
        start, end = (1, 5, 2), (4000001, 800005, 2)
        self.assertEqual(reader_idle(start, end, ['/']), 10)
        for requests in ([], ['/', '/'], ['/', '/site.css'], ['/', '/probe.webm']):
            with self.assertRaises(RuntimeError):
                reader_idle(start, end, requests)
        for elapsed in (100, 9000000):
            with self.assertRaises(RuntimeError):
                reader_idle(start, (elapsed, 10, 2), ['/'])

    def test_css_motion(self):
        normal = dict(reduced=False, animations=18, ms=4000)
        check_motion(normal)
        for sample in (None, dict(normal, reduced=True), dict(normal, animations=0), dict(normal, ms=20)):
            with self.assertRaises(RuntimeError):
                check_motion(sample)

    def test_texture_error(self):
        for value in (0, 0.5, 4):
            check_texture(value)
        for value in (None, True, -1, 4.1, '0', float('nan')):
            with self.assertRaises(RuntimeError):
                check_texture(value)

    def test_video_results(self):
        results = {name: dict(status='played', total=300, dropped=1, ms=5000)
                   for name in ('h264', 'av1', 'vp9')}
        check_video(results)
        for invalid in (dict(status='failed'), dict(total=0), dict(dropped=300), dict(ms=20)):
            with self.assertRaises(RuntimeError):
                check_video({**results, 'av1': {**results['av1'], **invalid}})
        del results['vp9']
        with self.assertRaises(RuntimeError):
            check_video(results)

    def test_invalid_intervals(self):
        for end in ((1, 50, 2), (3, 52, 1), (10, 21, 2)):
            with self.assertRaises(RuntimeError):
                load_percent((1, 44, 2), end)
