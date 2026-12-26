#!/usr/bin/env python3
"""Manage an independent Haiku overlay without modifying the upstream checkout."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

if __package__:
    from . import check_firmware, reader
else:
    import check_firmware, reader

ROOT = Path(__file__).resolve().parents[1]
LOCK = ROOT / 'release.json'
OUT = ROOT / 'out'
CACHE = Path.home() / '.cache' / 'haiku-probook'
REMOTE = 'https://github.com/haiku/haiku.git'
DRIVERS = 'src/add-ons/kernel/drivers/input'
PCH = 'src/add-ons/kernel/busses/i2c/pch'
ACPICA = 'src/add-ons/kernel/bus_managers/acpi/acpica/include'
PAGE = 'https://www.haiku-os.org/get-haiku/'
BRANCH = r'r[0-9]+(?:beta[0-9]+|(?:\.[0-9]+)*)'


def output(*cmd):
    return subprocess.check_output(cmd, text=True).strip()


def validate(lock):
    for key, pattern in [('branch', BRANCH), ('source', '[0-9a-f]{40}'),
                         ('iso_sha256', '[0-9a-f]{64}')]:
        if not re.fullmatch(pattern, lock.get(key, '')):
            raise ValueError(f'Campo inválido em release.json: {key}')
    return lock


def parse_page(html):
    # A release branch may exist for weeks before a public release.
    matches = set(re.findall(
        rf'([a-f0-9]{{64}})\s+haiku-({BRANCH})-x86_64-anyboot\.iso\b', html))
    if len(matches) != 1:
        raise ValueError('Confira manualmente a página oficial e o SHA-256 x86_64.')
    return matches.pop()


def latest():
    digest, branch = parse_page(output('curl', '-fsSL', '--max-time', '60', PAGE))
    ref = f'refs/heads/{branch}'
    sha, name = output('git', 'ls-remote', '--exit-code', REMOTE, ref).split()
    if name != ref:
        raise ValueError('Referência Git inesperada')
    return validate(dict(branch=branch, source=sha, iso_sha256=digest))


def sha256(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def iso(lock):
    CACHE.mkdir(parents=True, exist_ok=True)
    name = f"haiku-{lock['branch']}-x86_64-anyboot.iso"
    dest = CACHE / name
    if dest.exists():
        if sha256(dest) != lock['iso_sha256']:
            raise ValueError(f'SHA-256 incorreto. Separe o arquivo antes de baixar novamente: {dest}')
        return dest
    for mirror in ['mirrors.rit.edu/haiku', 'haiku-release.cdn.haiku-os.org',
                   'ftp.osuosl.org/pub/haiku']:
        url = f"https://{mirror}/{lock['branch']}/{name}"
        with tempfile.NamedTemporaryFile(dir=CACHE) as tmp:
            result = subprocess.run(['curl', '-fLSs', '--retry', '2', '--connect-timeout',
                                     '15', '--max-time', '1800', '-o', tmp.name, url])
            if result.returncode == 0 and sha256(Path(tmp.name)) == lock['iso_sha256']:
                # Hard link remains after the temporary name is removed.
                dest.hardlink_to(tmp.name)
                return dest
    raise RuntimeError('Nenhum espelho forneceu uma imagem com o SHA-256 esperado.')


def stage(lock, dest, *, lab=False):
    """Export only the files needed by the native driver, always from Git objects."""
    repo = CACHE / 'source.git'
    if not repo.exists():
        subprocess.run(['git', 'init', '--bare', '-q', repo], check=True)
    git = ['git', '-C', repo]
    rev = lock['source']
    if subprocess.run(git + ['cat-file', '-e', rev + '^{commit}'],
                      stderr=subprocess.DEVNULL).returncode:
        subprocess.run(git + ['fetch', '--no-tags', '--depth=1', REMOTE, rev], check=True)
    if output(*git, 'rev-parse', rev + '^{commit}') != rev:
        raise RuntimeError('Revisão inesperada')
    shutil.copytree(ROOT / 'native', dest)
    pkg = output(*git, 'show', rev + ':build/jam/packages/Haiku')
    if re.search(r'\bi2c_hid\b', pkg):
        raise RuntimeError('O Haiku já menciona i2c_hid no pacote. Reavalie o driver local.')
    notice = [output(*git, 'show', rev + ':License.md'), rev]
    roots = {DRIVERS + '/i2c_hid': 'i2c_hid', DRIVERS + '/hid_shared': 'hid_shared',
             PCH: 'pch', ACPICA: 'acpica'}
    paths = {'headers/private/device/power_managment.h': 'power_managment.h',
             'build/config_headers/kernel_debug_config.h': 'kernel_debug_config.h',
             'headers/private/input/keyboard_mouse_driver.h': 'sim/input.h',
             'headers/private/i2c/i2c.h': 'sim/i2c.h',
             'headers/private/drivers/lendian_bitfield.h': 'sim/lendian_bitfield.h',
             'headers/private/input/touchpad_settings.h': 'sim/touchpad_settings.h',
             'src/bin/hid_decode/UserlandHID.h': 'sim/UserlandHID.h'}
    # Haiku's own gesture code, for the touchpad simulation on the host.
    for name in ('movement_maker.cpp', 'movement_maker.h'):
        paths['src/add-ons/input_server/devices/mouse/' + name] = 'sim/' + name
    for name in ('Vector.h', 'kernel_cpp.h'):
        paths['headers/private/kernel/util/' + name] = 'sim/util/' + name
    for name in ('USB_hid_page_digitizers.h', 'USB_hid_page_generic_desktop.h'):
        paths['headers/os/drivers/usb/' + name] = 'sim/' + name
    for directory, local in roots.items():
        for name in output(*git, 'ls-tree', '-r', '--name-only', rev, directory).splitlines():
            if name.endswith(('.cpp', '.h')):
                paths[name] = Path(local) / Path(name).relative_to(directory)
    for name, relative in paths.items():
        path = dest / relative
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(subprocess.check_output(git + ['show', rev + ':' + name]))
        notice.extend(line.strip() for line in path.read_text().splitlines()
                      if 'copyright' in line.lower())
    (dest / 'NOTICE').write_text('\n'.join(dict.fromkeys(notice)) + '\n')
    for patch in sorted((ROOT / 'patches').glob('*.patch')):
        if lab and (patch.parent / 'lab' / patch.name).is_file():
            patch = patch.parent / 'lab' / patch.name
        # A separate working directory keeps the parent repository out of git apply.
        subprocess.run(['git', 'apply', '--check', patch], cwd=dest, check=True)
        subprocess.run(['git', 'apply', patch], cwd=dest, check=True)
    (dest / 'release.json').write_text(json.dumps(lock, indent=2) + '\n')


def prepare(lock):
    CACHE.mkdir(parents=True, exist_ok=True)
    OUT.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(dir=CACHE) as tmp:
        src = Path(tmp) / 'kit'
        stage(lock, src)
        reader.pack(src)
        check_firmware.stage(src, CACHE)
        dest = OUT / 'kit'
        if dest.exists():
            shutil.rmtree(dest)
        shutil.copytree(src, dest)
    return dest


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('command', choices=['check', 'update', 'prepare', 'iso', 'images', 'verify', 'verify-browser'])
    args = parser.parse_args()
    lock = validate(json.loads(LOCK.read_text()))
    if args.command in ('check', 'update'):
        candidate = latest()
        if lock == candidate:
            print('Base atualizada.', lock['branch'], lock['source'])
            return
        print('Base disponível:', json.dumps(candidate, indent=2))
        if args.command == 'check':
            raise SystemExit(2)
        prepare(candidate)  # Reject conflicting patches before changing the lock.
        LOCK.write_text(json.dumps(candidate, indent=2) + '\n')
        print('Revise git diff e recompile antes de adotar a nova base.')
    elif args.command == 'prepare':
        print(prepare(lock))
    elif args.command == 'iso':
        print(iso(lock))
    elif args.command in ('verify', 'verify-browser'):
        import verify
        verify.run(lock, CACHE, OUT, browser_only=args.command == 'verify-browser')
    else:
        import browser
        import check_controller
        import media
        kit = prepare(lock)
        check_controller.check(kit)
        browser.stage(kit, CACHE, lock["branch"])
        media.build(iso(lock), kit, CACHE, OUT)


if __name__ == '__main__':
    main()
