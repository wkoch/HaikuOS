import json
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest
from zipfile import ZipFile

from tools import reader


# The Ubuntu runner also exposes a Chromium launcher that may abort
# before loading the test page. Prefer its installed Google Chrome.
DOM_BROWSER = shutil.which('google-chrome') or shutil.which('chromium')


class Bundle(unittest.TestCase):
    def test_xpi(self):
        with tempfile.TemporaryDirectory() as temp:
            folder = Path(temp)
            first = reader.pack(folder).read_bytes()
            self.assertEqual(reader.pack(folder).read_bytes(), first)
            with ZipFile(folder/'leitura.xpi') as archive:
                manifest = json.loads(archive.read('manifest.json'))
                refs = [*manifest['background']['scripts'], manifest['browser_action']['default_popup'],
                        manifest['browser_action']['default_icon'], 'popup.js']
                for scripts in manifest['content_scripts']:
                    refs.extend(scripts['js'] + scripts['css'])
                for item in refs:
                    self.assertTrue(archive.read(item))
                self.assertEqual(set(archive.namelist()), set(reader.FILES))

    @unittest.skipUnless(shutil.which('node'), 'Node.js absent')
    def test_navigation(self):
        subprocess.run(['node', Path(__file__).with_name('reader_background.js')], check=True, timeout=15)

    @unittest.skipUnless(DOM_BROWSER, 'DOM engine absent')
    def test_extraction(self):
        self.run_dom(Path(__file__).with_name('reader_cases.js').read_text())

    @unittest.skipUnless(DOM_BROWSER, 'DOM engine absent')
    def test_outline_controls(self):
        self.run_dom('''
            const source = '<main><h1>Viagem</h1><h2>A</h2><h2>B</h2><h2>C</h2></main>';
            const doc = new DOMParser().parseFromString(
                Reader.render(source, 'https://example.org/', 'auto'), 'text/html');
            document.body.replaceWith(doc.body);
        ''' + (reader.ROOT/'page.js').read_text() + '''
            const select = document.querySelector('header .theme');
            const main = document.querySelector('main');
            for (const mode of ['resume','shop','news','blog','auto']) {
                select.value = mode;
                select.dispatchEvent(new Event('change'));
                const expected = mode === 'auto' ? 'text' : mode;
                if (document.body.dataset.theme !== expected || document.querySelector('main') !== main)
                    throw Error('theme replaced the article');
            }
            const menu = document.querySelector('.outline');
            const summary = menu.querySelector('summary');
            summary.click();
            if (!menu.open) throw Error('open');
            menu.dispatchEvent(new KeyboardEvent('keydown', {key:'Escape',bubbles:true}));
            if (menu.open || document.activeElement !== summary) throw Error('escape');
            summary.click();
            document.querySelector('main').click();
            if (menu.open) throw Error('outside');
            summary.click();
            menu.querySelectorAll('a')[1].click();
            if (menu.open || location.hash !== '#pb-section-2') throw Error('anchor');
            document.body.removeAttribute('id');
            document.body.removeAttribute('data-theme');
            document.body.textContent = 'reader cases OK';
        ''')

    def run_dom(self, script):
        with tempfile.TemporaryDirectory() as temp:
            folder = Path(temp)
            page = folder/'index.html'
            page.write_text('<!doctype html><meta charset="utf-8"><body><script>\n'
                            + (reader.ROOT/'extract.js').read_text() + '\n'
                            + script + '\n</script>')
            check = subprocess.run([DOM_BROWSER,
                                    '--headless','--disable-background-networking','--disable-gpu',
                                    '--no-first-run','--user-data-dir='+str(folder/'profile'),
                                    '--dump-dom', page.as_uri()],capture_output=True,text=True,timeout=25)
            self.assertEqual(check.returncode, 0, check.stderr[-2000:])
            self.assertIn('<body>reader cases OK</body>', check.stdout[-300:], check.stdout[-300:])
