"""Validate pinned Renoir firmware on the build host, without loading or packaging it."""
import hashlib
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
URL = 'https://gitlab.com/kernel-firmware/linux-firmware/-/raw/main/amdgpu/'
FILES = {
    'renoir_sdma.bin': 'cba8658ea950a99115ca46ee88c9622240632a0ca1731abbcd18b6d9be9e09de',
    'renoir_vcn.bin': '5b32a9f1ee1176babe56910fa1fa52df938b60665febbeab1ce0ee38cb4d5c98',
}


def check():
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        for name, digest in FILES.items():
            path = work / name
            subprocess.run(['curl', '-fsSL', '--proto', '=https', '--proto-redir', '=https',
                            '--max-time', '60', '--max-filesize', '1048576', '--retry', '2',
                            '-o', path, URL+name], check=True)
            if hashlib.sha256(path.read_bytes()).hexdigest() != digest:
                raise ValueError(f'Firmware divergente: {name}')
        binary = work / 'check'
        subprocess.run(['g++', '-std=c++17', '-Wall', '-Werror', '-O2', '-I', ROOT/'native',
                        ROOT/'tests/firmware_check.cpp', '-o', binary], check=True)
        subprocess.run([binary, *[work/name for name in FILES]], check=True, timeout=10)


if __name__ == '__main__':
    check()
