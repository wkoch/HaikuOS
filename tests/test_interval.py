import unittest

from tools.interval import differences


class Interval(unittest.TestCase):
    def sample(self, value, detailed=True):
        text = 'haiku-r1.hpkg\nprobook_i2c-0.5.0-1-x86_64.hpkg\n'
        for path in ('mouse', 'tablet'):
            node = f'/dev/input/{path}/i2c/0 04f3:312c'
            count = value if path == 'mouse' else 0
            text += (f'ELAN {node} reads={value} errors=0 empty=0 invalid=0 '
                     f'packets={value} dropped=0 delivered={count}\n')
            if detailed:
                text += (f'ELAN-events {node} primary={count} secondary=0 up={count} '
                         f'slow20ms=1 max_us={value}\n')
        return text

    def test_do_not_double_count_or_subtract_maxima(self):
        rows = differences(self.sample(4), self.sample(6))
        self.assertEqual(len(rows), 3)
        self.assertIn('packets=2', rows[0])
        self.assertIn('slow20ms=0', rows[0])
        self.assertIn('primary=2', rows[1])
        self.assertIn('primary=0', rows[2])
        self.assertNotIn('max_us', ''.join(rows))

    def test_older_reports(self):
        rows = differences(self.sample(4, False), self.sample(5, False))
        self.assertIn('delivered=1', rows[1])
        self.assertNotIn('primary=', rows[1])

    def test_incompatible_snapshots(self):
        for end in [self.sample(3), self.sample(5, False), '', self.sample(6).replace('r1', 'r2')]:
            with self.assertRaises(ValueError):
                differences(self.sample(4), end)
