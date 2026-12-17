"""Pin the two Renoir firmware files and their redistribution notice."""
import hashlib
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
RELEASE = '20261124'
URL = f'https://gitlab.com/kernel-firmware/linux-firmware/-/raw/{RELEASE}/'
FILES = {
    'amdgpu/renoir_sdma.bin': 'cba8658ea950a99115ca46ee88c9622240632a0ca1731abbcd18b6d9be9e09de',
    'amdgpu/renoir_vcn.bin': '5b32a9f1ee1176babe56910fa1fa52df938b60665febbeab1ce0ee38cb4d5c98',
    'LICENSES/LICENSE.amdgpu': '572872598565dc3513470de971a32bf9db301f47afeef3636345eadae33b2eee',
}


def fetch(cache, name, digest):
    cached = cache / digest
    if not cached.exists():
        with tempfile.NamedTemporaryFile(dir=cache) as tmp:
            subprocess.run(['curl', '-fsSL', '--proto', '=https', '--proto-redir', '=https',
                            '--max-time', '60', '--max-filesize', '1048576', '--retry', '2',
                            '-o', tmp.name, URL+name], check=True)
            data = Path(tmp.name).read_bytes()
            if hashlib.sha256(data).hexdigest() != digest:
                raise ValueError(f'Firmware ou licença divergente: {name}')
            cached.hardlink_to(tmp.name)
            return data
    if cached.is_symlink() or not cached.is_file() or cached.stat().st_size > 1048576:
        raise ValueError(f'Entrada inválida no cache de firmware: {cached}')
    data = cached.read_bytes()
    if hashlib.sha256(data).hexdigest() != digest:
        raise ValueError(f'Arquivo corrompido no cache de firmware: {cached}')
    return data


def stage(kit, cache):
    folder = cache / 'firmware'
    folder.mkdir(parents=True, exist_ok=True)
    files = {Path(name).name: fetch(folder, name, digest) for name, digest in FILES.items()}
    dest = kit / 'firmware'
    dest.mkdir()
    for name, data in files.items():
        (dest / name).write_bytes(data)


def check():
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        stage(work, Path.home()/'.cache/haiku-probook')
        binary = work / 'check'
        subprocess.run(['g++', '-std=c++17', '-Wall', '-Werror', '-O2', '-I', ROOT/'native',
                        ROOT/'tests/firmware_check.cpp', '-o', binary], check=True)
        images = [work/'firmware'/Path(name).name for name in FILES if name.endswith('.bin')]
        subprocess.run([binary, *images], check=True, timeout=10)


if __name__ == '__main__':
    check()
