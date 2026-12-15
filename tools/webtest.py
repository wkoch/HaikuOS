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


def check_texture(value):
    # Preserve tolerance for different YUV conversions in Canvas and GL.
    if type(value) not in (float, int) or not 0 <= value <= 4:
        raise RuntimeError(f'WebGL video texture mismatch: {value}')


def check_video(samples):
    if set(samples) != {'h264', 'vp9', 'av1'}:
        raise RuntimeError('Missing video tests')
    for codec, sample in samples.items():
        if (sample['status'] != 'played' or sample['total'] != 150
                or not 0 <= sample['dropped'] < 150 or sample['ms'] < 4500):
            raise RuntimeError(f'Incomplete playback: {codec}')


def load_percent(start, end):
    t0, u0, cores = start
    t1, u1, end_cores = end
    if t1 <= t0 or u1 < u0 or not cores or cores != end_cores:
        raise RuntimeError('Invalid CPU sample')
    return (u1 - u0)*100 / ((t1 - t0)*cores)



class Handler(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_GET(self):
        if self.path == '/start':
            self.server.started = cpu()
            self.send_response(204)
            self.end_headers()
            return
        if self.path not in FILES:
            self.send_error(404)
            return
        mime, name = FILES[self.path]
        data = Path(name).read_bytes()
        self.send_response(200)
        self.send_header('Content-Type', mime)
        self.send_header('Content-Length', str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def do_POST(self):
        if self.path not in ('/result', '/video') or not 1 <= int(self.headers['Content-Length']) <= 1024:
            self.send_error(400)
            return
        self.server.end = cpu()
        result = json.loads(self.rfile.read(int(self.headers['Content-Length'])))
        if self.path == '/video':
            codec = result['codec']
            load = load_percent(self.server.started, self.server.end)
            print(f"video {self.server.mode} {codec} status={result['status']} "
                  f"total={result['total']} dropped={result['dropped']} "
                  f"ms={result['ms']} vm_cpu={load:.1f}%", flush=True)
            self.server.video[codec] = result
        else:
            self.server.result = result
        self.send_response(204)
        self.end_headers()
        if self.path == '/result':
            self.server.done.set()


def run(mode):
    with ThreadingHTTPServer(('127.0.0.1', 0), Handler) as server:
        server.done = threading.Event()
        server.started = None
        server.mode = mode
        server.video = {}
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        url = 'http://127.0.0.1:%d/' % server.server_port
        print('firefox starting', mode, flush=True)
        if mode == 'eco':
            cmd = ['/system/bin/firefox-eco', url]
        else:
            profile = Path('/tmp/probook-webtest')
            profile.mkdir()
            cmd = ['/system/apps/Firefox/Firefox', '-no-remote', '-profile', str(profile), url]
        with open('firefox-' + mode + '.log', 'w') as log:
            firefox = subprocess.Popen(cmd, stdout=log, stderr=log)
            try:
                if not server.done.wait(95):
                    raise RuntimeError('Firefox timeout')
                result = server.result
                print('firefox result', result, flush=True)
                if (not result['ok'] or not server.started or result['frames'] < 5
                        or result['ms'] < 4000):
                    raise RuntimeError('Browser test incomplete')
                if not result['webgl']:
                    raise RuntimeError('WebGL pixel readback failed')
                check_texture(result.get('texture'))
                print(f'firefox {mode} texture OK', flush=True)
                check_video(server.video)
                print(f'firefox {mode} webgl h264 vp9 av1 OK', flush=True)
                load = load_percent(server.started, server.end)
                hz = 1000*result['frames']/result['ms']
                print(f'firefox {mode} fps={hz:.1f} vm_cpu={load:.1f}% webgl={result["webgl"]}', flush=True)
                print(f'firefox {mode} wasm canvas vp8 OK', flush=True)
                return hz
            finally:
                server.shutdown()
                if firefox.poll() is None:
                    firefox.terminate()
                    try:
                        firefox.wait(timeout=5)
                    except subprocess.TimeoutExpired:
                        firefox.kill()


if __name__ == '__main__':
    normal = run('normal')
    time.sleep(2)
    eco = run('eco')
    if eco > 34:
        raise RuntimeError('Firefox Eco ignored the frame rate setting')
