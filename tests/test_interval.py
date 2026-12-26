import unittest

from tools.interval import differences, session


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

    def test_touch_slots_are_a_descriptor_property(self):
        def screen(value, slots):
            return (self.sample(value).replace('312c', '2ad8')
                    + f'ELAN-touch /dev/input/tablet/i2c/0 04f3:2ad8 slots={slots} other_slot={value}\n')

        self.assertIn('slots=2 other_slot=3', differences(screen(1, 2), screen(4, 2))[2])
        for slots in (0, 3, 17):
            with self.assertRaises(ValueError):
                differences(screen(1, 2), screen(4, slots))

    def test_older_reports(self):
        rows = differences(self.sample(4, False), self.sample(5, False))
        self.assertIn('delivered=1', rows[1])
        self.assertNotIn('primary=', rows[1])

    def test_incompatible_snapshots(self):
        for end in [self.sample(3), self.sample(5, False), '', self.sample(6).replace('r1', 'r2')]:
            with self.assertRaises(ValueError):
                differences(self.sample(4), end)

    def test_rejects_duplicate_counter_fields_and_event_records(self):
        report = self.sample(4)
        events = next(line for line in report.splitlines() if line.startswith('ELAN-events '))
        for bad in (report.replace('reads=4', 'reads=4 reads=99', 1),
                    report + events + '\n'):
            with self.assertRaises(ValueError):
                differences(bad, report)

    def test_one_report_after_resets(self):
        def snapshot(stage, count, hits):
            lines = [line for line in self.sample(count).splitlines() if line.startswith('ELAN')]
            lines.append(f'panel hits={hits} primary={hits} secondary=0 up={hits}')
            return ''.join(f'snapshot {stage} {line}\n' for line in lines)

        report = (self.sample(25) + 'panel hits=0 primary=0 secondary=0 up=0\n'
                  + snapshot(0, 2, 0) + snapshot(1, 11, 9) + snapshot(2, 25, 1))
        result = session(report)
        self.assertIn('Alvos 9', result[0])
        self.assertIn('packets=9', result[1])
        self.assertIn('Alvos 1', result[4])
        self.assertIn('packets=14', result[5])
        self.assertIn('Alvos 0', result[8])
        self.assertIn('packets=0', result[9])
        for bad in (self.sample(25), report.replace('snapshot 1 ', 'snapshot 3 '),
                    report.replace('snapshot 1 panel', 'snapshot 1 missing')):
            with self.assertRaises(ValueError):
                session(bad)
