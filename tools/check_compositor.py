#!/usr/bin/env python3
"""Exercise the patched Firefox/Haiku bitmap handoff without building libxul."""
import argparse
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


def stage_swgl(target, tree):
    # The pinned HaikuPorts patch does not modify these two upstream files.
    path = Path('gfx/webrender_bindings/RenderCompositorSWGL.cpp')
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        (work/path.parent).mkdir(parents=True)
        for file in (path, path.with_suffix('.h')):
            shutil.copyfile(tree/file, work/file)
        subprocess.run(['git', 'apply', probook.ROOT/'video/firefox/haiku-swgl.patch'],
                       cwd=work, check=True)
        header = (work/path.with_suffix('.h')).read_text()
        source = (work/path).read_text()
        members = header[header.index('  void* mContext ='):header.index('  void ClearMappedBuffer();')]
        methods = ('ClearMappedBuffer', 'BeginFrame', 'AllocateMappedBuffer', 'CommitMappedBuffer',
                   'CancelFrame', 'RequestFullRender', 'Resume')
        parts = [members]
        for method in methods:
            start = source.rindex('\n',0,source.index('RenderCompositorSWGL::'+method+'('))+1
            parts.append(source[start:source.index('\n}', start)+2])
        (target/'SWGLMembers.inc').write_text(parts[0])
        (target/'SWGLMethods.inc').write_text('\n'.join(parts[1:])+'\n')
        shutil.copyfile(probook.ROOT/'tests/swgl.cpp', target/'swgl.cpp')


def check(tree=None):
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
        if tree:
            stage_swgl(work, tree)
            for mode in ('-DMOZ_WIDGET_HAIKU','-DTEST_CONTROL'):
                subprocess.run(['g++','-std=c++17','-O1','-Wall','-Wextra','-Werror',
                                '-fsanitize=address,undefined','-fno-sanitize-recover=all',
                                mode, work/'swgl.cpp','-o',exe], check=True)
                subprocess.run([exe], check=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--firefox', type=Path, help='Raiz dos fontes do Firefox 161 para testar o SWGL')
    check(parser.parse_args().firefox)
