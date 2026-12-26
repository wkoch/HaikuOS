"""Run only in the network-isolated Haiku guest; serve a fixed local test page."""
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
from pathlib import Path
import subprocess
import threading
import time


def cpu():
    values = subprocess.check_output(['probook-gpu', '--cpu'], text=True)
    return tuple(map(int, values.split()))


FILES = {'/': ('text/html; charset=utf-8', 'web.html'), '/probe.webm': ('video/webm', 'probe.webm'),
         '/vp9.webm': ('video/webm', 'vp9.webm'), '/av1.webm': ('video/webm', 'av1.webm'),
         '/h264.mp4': ('video/mp4', 'h264.mp4')}


def check_motion(sample):
    if (not sample or sample['reduced'] is not False or sample['ms'] < 3900
            or sample['animations'] != 18):
        raise RuntimeError(f'Expected all CSS animations: {sample}')


def check_texture(value):
    # Preserve tolerance for different YUV conversions in Canvas and GL.
    if type(value) not in (float, int) or not 0 <= value <= 4:
        raise RuntimeError(f'WebGL video texture mismatch: {value}')


def check_video(samples, minute=False):
    if set(samples) != {'h264', 'vp9', 'av1'}:
        raise RuntimeError('Missing video tests')
    for codec, sample in samples.items():
        long_clip = minute and codec == 'vp9'
        frames = 3600 if long_clip else 300
        if (sample['status'] != 'played' or sample['total'] != frames
                or not 0 <= sample['dropped'] < frames or sample['ms'] < (59500 if long_clip else 4500)
                or (long_clip and (not 42000 <= sample.get('after42', 0) < 60000
                                   or sample.get('media_ms') != 60000))):
            raise RuntimeError(f'Incomplete playback: {codec}')


def load_percent(start, end):
    t0, u0, cores = start
    t1, u1, end_cores = end
    if t1 <= t0 or u1 < u0 or not cores or cores != end_cores:
        raise RuntimeError('Invalid CPU sample')
    return (u1 - u0)*100 / ((t1 - t0)*cores)



def reader_idle(start, end, requests):
    # All counters are in microseconds. Exclude samples spanning a reload,
    # a site asset fetch, or a launch that ran the original document first.
    if requests != ['/'] or not 3_900_000 <= end[0]-start[0] <= 6_000_000:
        raise RuntimeError('Reader sample overlapped another request or stalled')
    return load_percent(start, end)


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_GET(self):
        if self.path in ('/', '/remember', '/site.css', '/probe.webm', '/again', '/confirmed', '/saved'):
            self.server.requests.append(self.path)
            print('browser GET', self.path, flush=True)
        if self.path in ('/confirmed', '/saved', '/site.css'):
            self.send_response(204)
            self.end_headers()
            if self.path == '/saved':
                self.server.done.set()
            if self.path == '/confirmed':
                self.server.confirmed.set()
            return
        if self.path in ('/remember', '/again'):
            signal = '/confirmed' if self.path == '/again' else '/saved'
            data = ('<!doctype html><meta charset="utf-8"><meta property="article:section" content="Cidade">'
                    '<article><h1>O jornal da serra</h1><p>Exemplo de uma notícia local com título, '
                    'editoria e texto para a segunda rodada do navegador.</p></article>'
                    f'<script>fetch("{signal}")</script>').encode()
            self.send_response(200)
            self.send_header('Content-Type','text/html; charset=utf-8')
            self.send_header('Content-Length',str(len(data)))
            self.end_headers()
            self.wfile.write(data)
            return
        if self.path == '/start':
            self.server.started = cpu()
            self.send_response(204)
            self.end_headers()
            return
        if self.path not in FILES:
            self.send_error(404)
            return
        mime, name = FILES[self.path]
        if name == 'vp9.webm' and self.server.minute:
            name = 'minute.webm'
        data = Path(name).read_bytes()
        self.send_response(200)
        if name == 'minute.webm':
            self.send_header('X-ProBook-Minute', '1')
        self.send_header('Content-Type', mime)
        self.send_header('Content-Length', str(len(data)))
        self.end_headers()
        self.wfile.write(data)
        if self.path == '/' and self.server.requests == ['/']:
            # Complete the HTTP/1.0 response before waiting, otherwise Firefox
            # may still be waiting for EOF while we measure a blank tab.
            self.wfile.flush()
            self.connection.shutdown(1)
            time.sleep(3)
            before = cpu()
            time.sleep(4)
            after = cpu()
            self.server.idle = reader_idle(before, after, self.server.requests.copy())
            print(f'reader idle ms={(after[0]-before[0])/1000:.0f} vm_cpu={self.server.idle:.1f}%', flush=True)

    def do_POST(self):
        if self.path not in ('/result', '/video', '/motion') or not 1 <= int(self.headers['Content-Length']) <= 1024:
            self.send_error(400)
            return
        self.server.end = cpu()
        result = json.loads(self.rfile.read(int(self.headers['Content-Length'])))
        if self.path == '/motion':
            load = load_percent(self.server.started, self.server.end)
            self.server.motion_load = load
            self.server.motion = result
            print(f"motion reduced={result['reduced']} "
                  f"animations={result['animations']} ms={result['ms']} vm_cpu={load:.1f}%", flush=True)
        elif self.path == '/video':
            codec = result['codec']
            load = load_percent(self.server.started, self.server.end)
            print(f"video {codec} status={result['status']} "
                  f"total={result['total']} dropped={result['dropped']} "
                  f"ms={result['ms']} vm_cpu={load:.1f}% "
                  f"after42={result.get('after42', 0)} media_ms={result.get('media_ms', 0)}", flush=True)
            self.server.video[codec] = result
        else:
            self.server.result = result
        self.send_response(204)
        self.end_headers()
        if self.path == '/result' and not result['ok']:
            self.server.done.set()


def run():
    with ThreadingHTTPServer(('127.0.0.1', 0), Handler) as server:
        server.done = threading.Event()
        server.confirmed = threading.Event()
        server.requests = []
        server.started = None
        server.video = {}
        server.minute = Path('minute.webm').is_file()
        server.motion = None
        server.idle = None
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        url = 'http://127.0.0.1:%d/' % server.server_port
        profile = Path('/tmp/probook-webtest')
        profile.mkdir()
        # Exercise AV1 in the disposable profile independently of the desktop preference.
        (profile/'user.js').write_text('user_pref("media.av1.enabled",true);\n')
        # Simulate navigation from an already open browser. During cold
        # startup Firefox can open command-line URLs before loading add-ons.
        def launch(path):
            start = profile/'launch.html'
            start.write_text('<!doctype html><script>setTimeout(()=>location.replace('
                             + json.dumps(url+path) + '),4000)</script>')
            return ['/system/apps/Firefox/Firefox', '-no-remote', '-profile', str(profile), start.as_uri()]
        with open('firefox.log', 'w') as log:
            firefox = subprocess.Popen(launch(''), stdout=log, stderr=log)
            try:
                for _ in range(190 if server.minute else 120):
                    if server.done.wait(1):
                        break
                    if _ == 16 and (profile/'extensions.json').exists():
                        addons = json.loads((profile/'extensions.json').read_text())['addons']
                        print('reader addon', [(a['id'],a['active']) for a in addons if 'probook.local' in a['id']])
                else:
                    raise RuntimeError('Firefox timeout')
                result = server.result
                print('firefox result', result, flush=True)
                if (not result['ok'] or not server.started or result['frames'] < 5
                        or result['ms'] < 4000):
                    raise RuntimeError('Browser test incomplete')
                if not result['webgl']:
                    raise RuntimeError('WebGL pixel readback failed')
                check_motion(server.motion)
                print('firefox normal motion OK', flush=True)
                if server.idle is None:
                    raise RuntimeError('No stationary reader measurement')
                print(f'firefox reader idle_delta_pp={server.motion_load-server.idle:.1f}', flush=True)
                print('firefox reader idle OK', flush=True)
                check_texture(result.get('texture'))
                print('firefox normal texture OK', flush=True)
                check_video(server.video, server.minute)
                if server.minute:
                    print('firefox continuous vp9 OK', flush=True)
                print('firefox normal webgl h264 vp9 av1 OK', flush=True)
                load = load_percent(server.started, server.end)
                hz = 1000*result['frames']/result['ms']
                print(f'firefox normal fps={hz:.1f} vm_cpu={load:.1f}% webgl={result["webgl"]}', flush=True)
                print('firefox normal wasm canvas vp8 OK', flush=True)
                if (server.requests[:2] != ['/', '/'] or server.requests.count('/') != 2
                        or server.requests.count('/remember') != 2
                        or '/site.css' not in server.requests or '/saved' not in server.requests):
                    raise RuntimeError(f'Reader flow incomplete: {server.requests}')
                print('firefox reader original OK', flush=True)
                subprocess.run(['sync'], check=True)
                time.sleep(2)
            finally:
                if firefox.poll() is None:
                    firefox.terminate()
                    try:
                        firefox.wait(timeout=5)
                    except subprocess.TimeoutExpired:
                        firefox.kill()

            time.sleep(2)
            with subprocess.Popen(launch('again'),stdout=log,stderr=log) as reopened:
                try:
                    if not server.confirmed.wait(35):
                        raise RuntimeError('Reader preference missing after Firefox restart')
                    addons = json.loads((profile/'extensions.json').read_text())['addons']
                    if not any(a['id'] == 'leitura@probook.local' and a['active'] for a in addons):
                        raise RuntimeError('Reader inactive after Firefox restart')
                    print('firefox reader saved OK', flush=True)
                    subprocess.run(['sync'], check=True)
                finally:
                    reopened.kill()
                    server.shutdown()
            return hz


if __name__ == '__main__':
    if run() < 45:
        raise RuntimeError('Animation rate below 45 fps in the reference VM')
