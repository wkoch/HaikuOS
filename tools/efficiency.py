"""Bounded Linux playback measurements. No titles, URLs or device serials."""
import math
import os
from pathlib import Path
import re
import statistics
import time


def percentile(values, fraction):
    if not values:
        return None
    return sorted(values)[math.ceil(len(values)*fraction)-1]


def choices(trace, count):
    rows = re.findall(r'^probook_cost (gpu|cpu) wall_us=(\d+) cpu_us=(\d+)$', trace, re.M)
    picks = re.findall(r'^probook_choice (cpu|gpu) gpu_us=\d+/\d+ cpu_us=\d+/\d+$', trace, re.M)
    if len(rows) != count or not picks or 'probook_guard ' in trace:
        raise ValueError('Amostragem adaptativa incompleta ou proteção ativada')
    gpu = sum(path == 'gpu' for path, _, _ in rows)
    lines = trace.splitlines()
    if (not 0 < gpu < count or
            gpu != lines.count('probook_transfer direct') + lines.count('probook_transfer staged') or
            lines.count('probook_output single') != count):
        raise ValueError('Contagem inconsistente das transferências adaptativas')
    wall = [int(row[1]) for row in rows]
    return dict(choices=picks, gpu_frames=gpu, cpu_frames=count-gpu,
                transfer_cpu_us=sum(int(row[2]) for row in rows),
                transfer_p95_us=percentile(wall, .95), transfer_p99_us=percentile(wall, .99))


def sensors(root=Path('/sys/class/drm')):
    # Don't report an arbitrary adapter on a multi-GPU system.
    devices = []
    for path in root.glob('renderD*/device'):
        try:
            if (path/'vendor').read_text().strip() == '0x1002':
                devices.append(path)
        except OSError:
            pass
    if len(devices) != 1:
        return {}
    base = devices[0]
    result = {}
    for field, pattern, scale, maximum in (
            ('gpu_pct', 'gpu_busy_percent', 1, 100), ('vcn_pct', 'vcn_busy_percent', 1, 100),
            ('memory_busy_pct', 'mem_busy_percent', 1, 100),
            ('gpu_w', 'hwmon/hwmon*/power1_average', 1e6, 1000),
            ('gpu_c', 'hwmon/hwmon*/temp1_input', 1000, 150)):
        try:
            value = int(next(base.glob(pattern)).read_text()) / scale
            if 0 <= value <= maximum:
                result[field] = value
        except (StopIteration, OSError, ValueError):
            continue
    return result


class PlaybackMeter:
    """Counter deltas for the private browser session. GPU sensors are device-wide."""
    def __init__(self):
        self.samples = []
        self.ticks = {}
        self.cpu = 0
        self.rss = 0

    def sample(self, session):
        rss = 0
        for entry in Path('/proc').glob('[0-9]*/stat'):
            try:
                fields = entry.read_text().rsplit(')', 1)[1].split()
                if int(fields[3]) != session:  # session ID, column 6
                    continue
                identity = entry.parent.name, fields[19]  # starttime
                ticks = int(fields[11]) + int(fields[12])
                self.cpu += max(0, ticks - self.ticks.get(identity, ticks if not self.samples else 0))
                self.ticks[identity] = ticks
                rss += int(fields[21])
            except (OSError, ValueError, IndexError, UnicodeError):
                continue
        self.rss = max(rss, self.rss)
        self.samples.append((time.monotonic(), sensors()))

    def report(self):
        if len(self.samples) < 2:
            return {}
        stats = dict(sample_s=round(self.samples[-1][0] - self.samples[0][0],3),
                     session_cpu_ms=round(self.cpu*1000/os.sysconf('SC_CLK_TCK')) if self.ticks else None,
                     session_rss_sum_peak_mib=round(self.rss*os.sysconf('SC_PAGE_SIZE')/1048576)
                     if self.rss else None, samples=len(self.samples))
        for field in ('gpu_pct', 'vcn_pct', 'memory_busy_pct', 'gpu_w', 'gpu_c'):
            values = [s[field] for _,s in self.samples if field in s]
            stats[field] = round(statistics.mean(values), 2) if values else None
        return stats
