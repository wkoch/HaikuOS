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


def phases(report):
    startup = report.get('startup')
    if (not isinstance(startup, list) or len(startup) != 3 or
            any(type(v) is not int for v in startup) or
            report.get('steady_p99_ms') is None):
        raise ValueError('Sem amostras suficientes após o primeiro segundo')
    boundary, frames, dropped = startup
    remaining = report['total'] - frames
    lost = report['dropped'] - dropped
    if (not 1000 <= boundary < report['ms'] or not 0 <= dropped <= frames or
            not 0 < frames < report['total'] or not 0 <= lost <= remaining):
        raise ValueError('Contadores de apresentação inconsistentes')
    return dict(startup_ms=boundary, startup_frames=frames, startup_dropped=dropped,
                steady_frames=remaining, steady_dropped=lost)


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


def summary(playback):
    """Compare only paired clips. The two compositor setups are independent."""
    groups = {}
    for row in playback:
        route = row['route']
        if route not in ('software', 'adaptive', 'copy', 'direct'):
            raise ValueError('Rota desconhecida')
        native = route in ('copy', 'direct')
        trial = row.get('trial', 1)
        key = (row['clip'], native, trial)
        pair = groups.setdefault(key, {})
        if route in pair:
            raise ValueError('Passagem duplicada')
        pair[route] = row
        if (row['startup_frames'] + row['steady_frames'] != row['total'] or
                row['startup_dropped'] + row['steady_dropped'] != row['dropped'] or
                not all(0 <= row[p+'_dropped'] <= row[p+'_frames'] and row[p+'_frames'] > 0
                        for p in ('startup', 'steady'))):
            raise ValueError('Contagem inconsistente de quadros')
    for (_, native, _), pair in groups.items():
        names = ('copy', 'direct') if native else ('software', 'adaptive')
        if set(pair) != set(names):
            raise ValueError('Falta a outra rota no par')
        first, second = map(pair.get, names)
        if any(first[k] != second[k] for k in ('total', 'ms', 'checksum')):
            raise ValueError('Clipes incompatíveis na comparação')

    output = {}
    for route in ('software', 'adaptive', 'copy', 'direct'):
        rows = [pair[route] for pair in groups.values() if route in pair]
        if not rows:
            continue
        stats = {key:sum(r[key] for r in rows) for key in
                 ('total', 'dropped', 'startup_frames', 'startup_dropped', 'steady_frames', 'steady_dropped')}
        seconds = sum(r.get('sample_s') or 0 for r in rows)
        stats['cpu_ms_s'] = stats['gpu_w'] = None
        # An incomplete sensor record must never reduce the reported average.
        if all((r.get('sample_s') or 0) > 0 for r in rows):
            if all(r.get('session_cpu_ms') is not None for r in rows):
                stats['cpu_ms_s'] = round(sum(r['session_cpu_ms'] for r in rows)/seconds, 1)
            if all(r.get('gpu_w') is not None for r in rows):
                stats['gpu_w'] = round(sum(r['gpu_w']*r['sample_s'] for r in rows)/seconds, 2)
        output[route] = stats
    return output


if __name__ == '__main__':
    import argparse
    import json
    parser = argparse.ArgumentParser(description='Resumo dos pares de reprodução do Firefox a partir de 0.25.0')
    parser.add_argument('report', type=Path)
    args = parser.parse_args()
    try:
        data = summary(json.loads(args.report.read_text())['playback'])
        if not data:
            raise ValueError('Sem clipes')
    except (ValueError, OSError, KeyError, TypeError) as error:
        parser.error(f'Relatório ausente ou incompatível ({error})')
    print('Rota          CPU ms/s   GPU W    Descartes/quadros (início, restante, total)')
    for route, stats in data.items():
        ratios = '  '.join(f"{stats[p+'dropped']}/{stats[p+'frames'] if p else stats['total']}"
                           for p in ('startup_', 'steady_', ''))
        cpu = stats['cpu_ms_s'] if stats['cpu_ms_s'] is not None else 'n/d'
        power = stats['gpu_w'] if stats['gpu_w'] is not None else 'n/d'
        print(f'{route:12} {cpu:>9} {power:>7}    {ratios}')
