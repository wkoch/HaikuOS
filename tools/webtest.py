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


FILES = {'/': ('text/html; charset=utf-8', 'web.html'), '/probe.webm': ('video/webm', 'probe.webm')}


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
        if self.path != '/result' or not 1 <= int(self.headers['Content-Length']) <= 1024:
            self.send_error(400)
            return
        self.server.end = cpu()
        self.server.result = json.loads(self.rfile.read(int(self.headers['Content-Length'])))
        self.send_response(204)
        self.end_headers()
        self.server.done.set()


def run(mode):
    with ThreadingHTTPServer(('127.0.0.1', 0), Handler) as server:
        server.done = threading.Event()
        server.started = None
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
                if not server.done.wait(55):
                    raise RuntimeError('Firefox timeout')
                result = server.result
                print('firefox result', result, flush=True)
                if (not result['ok'] or not server.started or result['frames'] < 5
                        or result['ms'] < 4000):
                    raise RuntimeError('Browser test incomplete')
                t0, u0, cores = server.started
                t1, u1, end_cores = server.end
                if t1 <= t0 or u1 < u0 or cores != end_cores:
                    raise RuntimeError('Invalid CPU sample')
                load = (u1 - u0)*100 / ((t1 - t0)*cores)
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
