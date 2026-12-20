#!/usr/bin/env python3
"""Exercise the patched Firefox/Haiku bitmap handoff without building libxul."""
from pathlib import Path
import subprocess
import tempfile

if __package__:
    from . import probook, radeon_lab
else:
    import probook, radeon_lab

REVISION = 'e739e3070ea3e7fee0b11f358232be2957b2ed09'
NAME = 'firefox-161.0.patchset'
DIGEST = 'ee2b74bae1b780c6b6dc8aa372b64d4c5283cf47be9ae8884a4d9d0967e9dea9'
URL = f'https://raw.githubusercontent.com/haikuports/haikuports/{REVISION}/www-client/firefox/patches/{NAME}'
SOURCE = 'widget/haiku/HaikuWindowBuffer.cpp'


def check():
    cache = probook.CACHE/'radeon'
    cache.mkdir(parents=True, exist_ok=True)
    port = radeon_lab.fetch(cache, NAME, URL, DIGEST)
    patch = probook.ROOT/'video/firefox/haiku-compositor.patch'
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        subprocess.run(['git', 'apply', '--include='+SOURCE, port], cwd=work, check=True)
        subprocess.run(['git', 'apply', patch], cwd=work, check=True)
        code = (work/SOURCE).read_text()
        start = code.index('void HaikuWindowBuffer::EndRemoteDrawingInRegion(')
        end = code.index('void HaikuWindowBuffer::DrawToView(', start)
        (work/'HaikuEnd.inc').write_text(code[start:end])
        exe = work/'check'
        subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
                        '-Wno-unused-parameter', '-O1', '-g', '-I', work,
                        '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                        probook.ROOT/'tests/firefox_compositor.cpp', '-o', exe], check=True)
        subprocess.run([exe], check=True)


if __name__ == '__main__':
    check()
