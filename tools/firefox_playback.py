"""Run a local H.264, H.265 or VP9 playback test in an isolated Linux Firefox profile."""
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import os
from pathlib import Path
import secrets
import subprocess
import tempfile
from threading import Event, Thread

PAGE = b'''<!doctype html><meta charset=utf-8><video muted></video><script>
(async () => {
  const v = document.querySelector("video");
  try {
    v.src = URL.createObjectURL(await (await fetch("clip")).blob());
    const ended = new Promise((resolve, reject) => {v.onended=resolve; v.onerror=reject;});
    await v.play();
    await ended;
    const canvas = document.createElement("canvas");
    const ctx = canvas.getContext("2d");
    ctx.drawImage(v, 0, 0, 160, 90);
    const pixels = ctx.getImageData(0,0,160,90).data;
    const q = v.getVideoPlaybackQuality();
    const report = {width:v.videoWidth,height:v.videoHeight,ms:Math.round(1000*v.currentTime),
        total:q.totalVideoFrames, dropped:q.droppedVideoFrames,
        bright:pixels.some((x,i)=>i%4===0 && x>180), dark:pixels.some((x,i)=>i%4===0 && x<50)};
    await fetch("result", {method:"POST",body:JSON.stringify(report)});
  } catch { await fetch("result", {method:"POST",body:"{}"}); }
})();
</script>'''


def validate(result, trace, codec='h264'):
    if (result.get('width') != 1920 or result.get('height') != 1080 or
            result.get('ms') != 5000 or result.get('total') != 300 or
            not result.get('bright') or not result.get('dark') or
            not 0 <= result.get('dropped',300) < 300):
        raise ValueError('Reprodução Full HD incompleta ou sem pixels válidos')
    lines = [line for line in trace.splitlines() if line.startswith('probook_ffmpeg ')]
    if len(lines) != 300 or any(line != f'probook_ffmpeg {codec} vulkan 1920x1080 yuv420p' for line in lines):
        raise ValueError(f'Firefox sem comprovação de 300 quadros Vulkan ({len(lines)} registros)')
    return result['dropped']


def verify_shared(trace, require_gpu=False):
    # Require Gecko itself to confirm use of its ImageBufferWrapper.
    if (trace.splitlines().count('probook_output single') != 300 or
            trace.count('Create a video data from a shmem image=') != 300):
        raise ValueError('Firefox não confirmou 300 imagens em memória compartilhada')
    allocations = [line for line in trace.splitlines() if line.startswith('probook_scratch ')]
    transfers = [line for line in trace.splitlines() if line.startswith('probook_transfer ')]
    if transfers or require_gpu:
        direct = transfers.count('probook_transfer direct')
        staged = transfers.count('probook_transfer staged')
        if allocations or len(transfers) != 300 or direct + staged != 300:
            raise ValueError(f'Separação pela GPU incompleta ({len(transfers)} transferências)')
        return direct, staged
    if allocations != ['probook_scratch 1036800']:
        raise ValueError(f'Esperava uma única alocação UV em 1080p, obtive {len(allocations)}')


def run(executable, libraries, clip):
    prefix = '/'+secrets.token_hex(16)+'/'
    received = Event()
    result = {}
    content = clip.read_bytes()

    class Handler(BaseHTTPRequestHandler):
        def log_message(self, *args):
            pass

        def do_GET(self):
            if self.path not in (prefix,prefix+'clip'):
                return self.send_error(404)
            body = PAGE if self.path == prefix else content
            self.send_response(200)
            self.send_header('Content-Type','text/html' if self.path == prefix else ('video/webm' if clip.suffix == '.webm' else 'video/mp4'))
            self.send_header('Content-Length',str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def do_POST(self):
            length = int(self.headers.get('Content-Length','0'))
            if self.path != prefix+'result' or not 0 < length < 512:
                return self.send_error(400)
            result.update(json.loads(self.rfile.read(length)))
            self.send_response(204)
            self.end_headers()
            received.set()

    with tempfile.TemporaryDirectory() as tmp, ThreadingHTTPServer(('127.0.0.1',0),Handler) as server:
        profile = Path(tmp)
        (profile/'user.js').write_text('user_pref("browser.shell.checkDefaultBrowser",false);\n'
            'user_pref("datareporting.policy.dataSubmissionEnabled",false);\n'
            'user_pref("media.autoplay.default",0);\n')
        env = dict(os.environ, LD_LIBRARY_PATH=str(libraries), PROBOOK_VIDEO_TRACE='1',
                   PROBOOK_VIDEO_SOFTWARE='0', PROBOOK_VIDEO_CPU_SPLIT='0',
                   PROBOOK_VIDEO_STAGE='0', PROBOOK_VP9_BUNDLED='0', MOZ_LOG='FFmpegVideo:5')
        url = f'http://127.0.0.1:{server.server_port}{prefix}'
        log = profile/'playback.log'
        with log.open('w') as output, subprocess.Popen(
                [executable,'-headless','-no-remote','-profile',profile,url],
                env=env,stdout=output,stderr=subprocess.STDOUT) as process:
            Thread(target=server.serve_forever,daemon=True).start()
            try:
                if not received.wait(45):
                    raise RuntimeError('Tempo esgotado no teste do Firefox')
            finally:
                server.shutdown()
                if process.poll() is None:
                    process.terminate()
                    try:
                        process.wait(timeout=8)
                    except subprocess.TimeoutExpired:
                        process.kill()
        trace = log.read_text(errors='replace')
        dropped = validate(result, trace, clip.stem)
        direct, staged = verify_shared(trace, require_gpu=True)
        rejected = trace.splitlines().count('probook_import rejected')
        print(f'Firefox Linux {clip.stem} 1080p60 via Vulkan, 300 decodificados, descartes {dropped}, imagens compartilhadas OK, separação UV na GPU, {direct} diretas e {staged} intermediárias, {rejected} importações recusadas')
