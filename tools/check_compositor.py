#!/usr/bin/env python3
"""Exercise the patched Firefox/Haiku bitmap handoff without building libxul."""
from pathlib import Path
import shutil
import subprocess
import tempfile

if __package__:
    from . import probook
else:
    import probook

REVISION = 'e739e3070ea3e7fee0b11f358232be2957b2ed09'
NAME = 'firefox-161.0.patchset'
DIGEST = 'ee2b74bae1b780c6b6dc8aa372b64d4c5283cf47be9ae8884a4d9d0967e9dea9'
URL = f'https://raw.githubusercontent.com/haikuports/haikuports/{REVISION}/www-client/firefox/patches/{NAME}'
SOURCE = 'widget/haiku/HaikuWindowBuffer.cpp'


def stage(target, fetch):
    cache = probook.CACHE/'radeon'
    cache.mkdir(parents=True, exist_ok=True)
    port = fetch(cache, NAME, URL, DIGEST)
    patch = probook.ROOT/'video/firefox/haiku-compositor.patch'
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        subprocess.run(['git', 'apply', '--include='+SOURCE, '--include='+SOURCE[:-3]+'h', port], cwd=work, check=True)
        subprocess.run(['git', 'apply', patch], cwd=work, check=True)
        code = (work/SOURCE).read_text()
        header = (work/SOURCE).with_suffix('.h').read_text()
        # Compile both the actual class declaration and every method.
        declaration = header[header.index('class HaikuWindowBuffer final'):header.index('}  // namespace')]
        body = code[code.index('HaikuWindowBuffer::HaikuWindowBuffer()'):code.index('}  // namespace')]
        (target/'HaikuWindow.inc').write_text(declaration + body)
        shutil.copyfile(probook.ROOT/'tests/firefox_compositor.cpp', target/'firefox_compositor.cpp')


def check():
    if __package__:
        from . import radeon_lab
    else:
        import radeon_lab
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        stage(work, radeon_lab.fetch)
        exe = work/'check'
        subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
                        '-Wno-unused-parameter', '-O1', '-g', '-I', work,
                        '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                        work/'firefox_compositor.cpp', '-o', exe], check=True)
        subprocess.run([exe], check=True)


if __name__ == '__main__':
    check()
