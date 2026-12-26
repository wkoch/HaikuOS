#!/usr/bin/env python3
"""Compare capturas embutidas em um relatório ou dois arquivos do mesmo boot."""
import argparse
from pathlib import Path
import re


def parse(report):
    versions = frozenset(re.findall(r'^(?:haiku-|probook_i2c-)[^\s]+\.hpkg$', report, re.M))
    if len(versions) != 2:
        raise ValueError('São necessários dois relatórios da imagem I²C.')
    devices, paths, events, touch = {}, {}, {}, {}
    for line in report.splitlines():
        row = re.fullmatch(r'(ELAN|ELAN-events|ELAN-touch) (/dev/input/(?:mouse|tablet|touchpad)/i2c/\d+) '
                           r'(04f3:(?:312c|2ad8)) ((?:[a-z0-9_]+=[0-9]+ ?)+)', line)
        if not row:
            continue
        kind, path, product, data = row.groups()
        counts = {}
        for pair in data.split():
            key, value = pair.split('=', 1)
            if key in counts:
                raise ValueError('Contadores ELAN duplicados.')
            counts[key] = int(value)
        identity = (product, path)
        if kind == 'ELAN':
            expected = {'reads', 'errors', 'empty', 'invalid', 'packets', 'dropped', 'delivered'}
            if set(counts) != expected or identity in paths:
                raise ValueError('Contadores ELAN incompletos ou duplicados.')
            paths[identity] = {'delivered': counts.pop('delivered')}
            # A physical device can export multiple paths. Use its latest sample once.
            if product not in devices or counts['reads'] >= devices[product]['reads']:
                devices[product] = counts
        elif kind == 'ELAN-touch':
            if (set(counts) != {'slots', 'other_slot'} or identity in touch
                    or not 1 <= counts['slots'] <= 16):
                raise ValueError('Contadores de toque inválidos.')
            touch[identity] = counts
        else:
            if (set(counts) != {'primary', 'secondary', 'up', 'slow20ms', 'max_us'}
                    or identity in events):
                raise ValueError('Contadores de clique incompletos.')
            events[identity] = counts
    if not paths or (events and set(events) != set(paths)):
        raise ValueError('Faltam contadores de entrada.')
    for (product, path), counts in events.items():
        devices[product]['slow20ms'] = max(devices[product].get('slow20ms', 0), counts['slow20ms'])
        paths[product, path].update({k: counts[k] for k in ('primary', 'secondary', 'up')})
    for identity, counts in touch.items():
        if identity not in paths:
            raise ValueError('Contadores de toque sem dispositivo.')
        paths[identity].update(counts)
    return versions, devices, paths


def differences(before, after):
    first, devices, paths = parse(before)
    last, end_devices, end_paths = parse(after)
    if first != last or devices.keys() != end_devices.keys() or paths.keys() != end_paths.keys():
        raise ValueError('A versão ou o conjunto de dispositivos mudou entre as coletas.')

    def delta(a, b):
        if a.keys() != b.keys() or any(b[k] < v for k, v in a.items()):
            raise ValueError('Contadores incompatíveis. Confira a ordem e se houve reinício.')
        if a.get('slots') != b.get('slots'):
            raise ValueError('A configuração da tela mudou entre as coletas.')
        return ' '.join(f'{k}={v if k == "slots" else b[k]-v}' for k, v in a.items())

    lines = []
    for product in sorted(devices):
        lines.append(product + '  ' + delta(devices[product], end_devices[product]))
        for key in sorted(paths):
            if key[0] == product:
                lines.append('  ' + key[1] + '  ' + delta(paths[key], end_paths[key]))
    return lines


def session(report):
    """Read the baseline, rounds closed by Reset, and final state from one report."""
    versions = re.findall(r'^(?:haiku-|probook_i2c-)[^\s]+\.hpkg$', report, re.M)
    stages = {}
    for number, line in re.findall(r'^snapshot ([0-8]) (.+)$', report, re.M):
        stages.setdefault(int(number), []).append(line)
    if not stages or sorted(stages) != list(range(len(stages))):
        raise ValueError('Histórico ausente ou incompleto. Para a versão 0.5.0 use dois arquivos.')

    def summary(text):
        match = re.search(r'^panel hits=([0-9]) primary=([0-9]+) secondary=([0-9]+) up=([0-9]+)$',
                          text, re.M)
        if not match:
            raise ValueError('Faltam os contadores do painel.')
        hits, primary, secondary, up = match.groups()
        return (f'Alvos {hits}, principais {primary}, secundários {secondary}, '
                f'liberações {up}')

    previous = '\n'.join(versions + stages[0])
    result = []
    for idx in range(1, len(stages) + 1):
        current = '\n'.join(versions + stages[idx]) if idx in stages else report
        result.append(f'Etapa {idx}  {summary(current)}')
        result.extend(differences(previous, current))
        previous = current
    return result


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('antes', type=Path)
    parser.add_argument('depois', type=Path, nargs='?')
    args = parser.parse_args()
    try:
        before = args.antes.read_text()
        rows = differences(before, args.depois.read_text()) if args.depois else session(before)
        print(*rows, sep='\n')
    except (OSError, ValueError) as error:
        parser.error(str(error))
