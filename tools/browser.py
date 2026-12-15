"""Stage hash-pinned HaikuPorts packages for the experimental image only."""
import argparse
import concurrent.futures
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

if __package__:
    from . import ports
    from .probook import ROOT, validate, sha256
else:
    import ports
    from probook import ROOT, validate, sha256


LOCK = ROOT / 'browser.json'


def pins(branch, lock=None):
    if lock is None:
        lock = json.loads(LOCK.read_text())
    if branch != lock['branch']:
        raise ValueError('Revalide browser.json ao trocar de lançamento do Haiku.')
    names = set()
    for filename, digest in lock['packages'].items():
        match = re.fullmatch(r'([a-z0-9_]+)-[a-zA-Z0-9._~]+-\d+-(?:x86_64|any)\.hpkg', filename)
        if not match or match[1] in names or not re.fullmatch('[0-9a-f]{64}', digest):
            raise ValueError('Pacote inválido em browser.json')
        names.add(match[1])
    if 'firefox' not in names:
        raise ValueError('Firefox ausente de browser.json')
    return lock['packages']


def fetch(cache, branch, filename, digest):
    path = cache / filename
    if not path.exists():
        url = f'https://eu.hpkg.haiku-os.org/haikuports/{branch}/x86_64/current/packages/{filename}'
        with tempfile.NamedTemporaryFile(dir=cache) as tmp:
            subprocess.run(['curl', '-fsSL', '--proto', '=https', '--proto-redir', '=https',
                            '--connect-timeout', '20', '--max-time', '1200', '--retry', '2',
                            '-o', tmp.name, url], check=True)
            if sha256(Path(tmp.name)) != digest:
                raise ValueError(f'Pacote do HaikuPorts divergente: {filename}')
            path.hardlink_to(tmp.name)
    if path.is_symlink() or sha256(path) != digest:
        raise ValueError(f'SHA-256 incorreto no cache: {filename}')
    return path


def stage(kit, cache, branch):
    packages = pins(branch)
    target = kit / 'browser'
    target.mkdir()
    cache = cache / 'browser'
    cache.mkdir(exist_ok=True)
    with concurrent.futures.ThreadPoolExecutor(max_workers=4) as pool:
        jobs = [pool.submit(fetch, cache, branch, name, digest)
                for name, digest in packages.items()]
        for job in jobs:
            path = job.result()
            shutil.copyfile(path, target / path.name)
    (target / 'SHA256SUMS').write_text(''.join(f'{h}  {name}\n' for name, h in packages.items()))


def candidate(branch, previous):
    base = f'https://eu.hpkg.haiku-os.org/haikuports/{branch}/x86_64/current'

    def read(filename, maximum):
        return subprocess.check_output(['curl', '-fsSL', '--proto', '=https', '--proto-redir',
                                        '=https', '--max-time', '120', '--max-filesize', str(maximum),
                                        '--retry', '2', f'{base}/{filename}'])

    digest = read('repo.sha256', 128).decode().strip()
    index = read('repo', 32*1024**2)
    if hashlib.sha256(index).hexdigest() != digest:
        raise ValueError('Índice divergente. Tente novamente após a sincronização do espelho.')
    names = {name.split('-')[0] for name in pins(previous['branch'], previous)}
    selected = ports.select(index, names)
    updated = dict(branch=branch, repo_sha256=digest, packages=selected)
    pins(branch, updated)
    if branch == previous['branch'] and previous['packages'] == selected:
        return previous  # Ignore changes to unrelated ports.
    return updated


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('command', choices=['check', 'update'])
    args = parser.parse_args()
    release = validate(json.loads((ROOT / 'release.json').read_text()))
    old = json.loads(LOCK.read_text())
    new = candidate(release['branch'], old)
    if new == old:
        print('Firefox e dependências conferidos.')
    else:
        print('Pacotes candidatos:', *sorted(set(new['packages']) - set(old['packages'])))
        if args.command == 'check':
            raise SystemExit(2)
        LOCK.write_text(json.dumps(new, indent=2, sort_keys=True) + '\n')
        print('Revise browser.json e valide as imagens antes de publicar.')
