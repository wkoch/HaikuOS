"""Apply the VP9 change to copies of HaikuPorts-patched Firefox 161 sources."""
import argparse
import hashlib
from pathlib import Path
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
FILES = {
    'PDMFactory.cpp': '05d682177d32530a0b4160e1771eb6f51e8cf4499a70a6950a878f531d09e2e9',
    'PDMFactory.h': '58dd78490f69a92037d1e77a4373e8804700da735a12fa2263be20de806bcfb7',
}


def check(source, work):
    folder = Path('dom/media/platforms')
    (work/folder).mkdir(parents=True)
    for name, digest in FILES.items():
        file = source/folder/name
        if hashlib.sha256(file.read_bytes()).hexdigest() != digest:
            raise ValueError(f'Revise a versão e os patches do HaikuPorts em {name}')
        shutil.copyfile(file,work/folder/name)
    subprocess.run(['git','apply',ROOT/'video/firefox/haiku-vp9.patch'],cwd=work,check=True)
    code = (work/folder/'PDMFactory.cpp').read_text()
    start = code.rindex('#if defined(MOZ_WIDGET_HAIKU)', 0, code.index('  const bool preferVP9 ='))
    stop = code.index('    if (candidate->Supports', start)
    (work/'selection.inc').write_text(code[start:stop])
    subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror','-DMOZ_WIDGET_HAIKU',
                    '-DMOZ_FFMPEG','-I',work,ROOT/'tests/vp9_order.cpp','-o',work/'order'],check=True)
    subprocess.run([work/'order'], check=True)
    print('Seleção VP9 verificada em 64 combinações e quatro pontos de retomada.')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source',type=Path)
    with tempfile.TemporaryDirectory() as tmp:
        check(parser.parse_args().source,Path(tmp))
