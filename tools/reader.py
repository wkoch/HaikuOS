"""Build a reproducible application-scope Firefox extension for HaikuPorts."""
import json
from pathlib import Path
import zipfile

ROOT = Path(__file__).resolve().parents[1] / 'reader'
FILES = ('manifest.json', 'background.js', 'extract.js', 'page.js', 'reader.css',
         'popup.html', 'popup.js', 'book.svg')


def pack(folder):
    manifest = json.loads((ROOT/'manifest.json').read_text())
    assert manifest['browser_specific_settings']['gecko']['id'] == 'leitura@probook.local'
    path = folder / 'leitura.xpi'
    with zipfile.ZipFile(path, 'w') as bundle:
        for name in FILES:
            bundle.writestr(zipfile.ZipInfo(name), (ROOT/name).read_bytes(),
                            compress_type=zipfile.ZIP_DEFLATED)
    return path
