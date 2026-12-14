#!/usr/bin/env python3
"""Compare two snapshots from a single ProBook live session."""
import argparse
from pathlib import Path
import re


def parse(report):
    versions = frozenset(re.findall(r'^(?:haiku-|probook_i2c-)[^\s]+\.hpkg$', report, re.M))
    if len(versions) != 2:
        raise ValueError('São necessários dois relatórios da imagem I²C.')
    devices, paths, events = {}, {}, {}
    for line in report.splitlines():
        row = re.fullmatch(r'(ELAN|ELAN-events) (/dev/input/(?:mouse|tablet)/i2c/\d+) '
                           r'(04f3:(?:312c|2ad8)) ((?:[a-z0-9_]+=[0-9]+ ?)+)', line)
        if not row:
            continue
        kind, path, product, data = row.groups()
        counts = {k: int(v) for k, v in (pair.split('=') for pair in data.split())}
        identity = (product, path)
        if kind == 'ELAN':
            expected = {'reads', 'errors', 'empty', 'invalid', 'packets', 'dropped', 'delivered'}
            if set(counts) != expected or identity in paths:
                raise ValueError('Contadores ELAN incompletos ou duplicados.')
            paths[identity] = {'delivered': counts.pop('delivered')}
            # A physical device can export multiple paths. Use its latest sample once.
            if product not in devices or counts['reads'] >= devices[product]['reads']:
                devices[product] = counts
        else:
            if set(counts) != {'primary', 'secondary', 'up', 'slow20ms', 'max_us'}:
                raise ValueError('Contadores de clique incompletos.')
            events[identity] = counts
    if not paths or (events and set(events) != set(paths)):
        raise ValueError('Faltam contadores de entrada.')
    for (product, path), counts in events.items():
        devices[product]['slow20ms'] = max(devices[product].get('slow20ms', 0), counts['slow20ms'])
        paths[product, path].update({k: counts[k] for k in ('primary', 'secondary', 'up')})
    return versions, devices, paths


def differences(before, after):
    first, devices, paths = parse(before)
    last, end_devices, end_paths = parse(after)
    if first != last or devices.keys() != end_devices.keys() or paths.keys() != end_paths.keys():
        raise ValueError('A versão ou o conjunto de dispositivos mudou entre as coletas.')

    def delta(a, b):
        if a.keys() != b.keys() or any(b[k] < v for k, v in a.items()):
            raise ValueError('Contadores incompatíveis. Confira a ordem e se houve reinício.')
        return ' '.join(f'{k}={b[k]-v}' for k, v in a.items())

    lines = []
    for product in sorted(devices):
        lines.append(product + '  ' + delta(devices[product], end_devices[product]))
        for key in sorted(paths):
            if key[0] == product:
                lines.append('  ' + key[1] + '  ' + delta(paths[key], end_paths[key]))
    return lines


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('antes', type=Path)
    parser.add_argument('depois', type=Path)
    args = parser.parse_args()
    try:
        print(*differences(args.antes.read_text(), args.depois.read_text()), sep='\n')
    except (OSError, ValueError) as error:
        parser.error(str(error))
