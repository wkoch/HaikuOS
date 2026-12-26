"""Run a local H.264, H.265 or VP9 playback test in an isolated Linux Firefox profile."""
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import os
from pathlib import Path
import secrets
import subprocess
import tempfile
from threading import Event, Thread
import time

if __package__:
    from . import efficiency
else:
    import efficiency

PAGE = b'''<!doctype html><meta charset=utf-8><video muted></video><script>
(async () => {
  const v = document.querySelector("video");
  try {
    v.src = URL.createObjectURL(await (await fetch("clip")).blob());
    const ended = new Promise((resolve, reject) => {v.onended=resolve; v.onerror=reject;});
    const sizes = [], gaps = [];
    let last, callbacks = 0, startup, after42;
    const steady = [];
    function observe(time, frame) {
        const size = frame.width + "x" + frame.height;
        if (sizes.at(-1) !== size) sizes.push(size);
        if (!after42 && frame.mediaTime >= 42)
            after42 = Math.round(frame.mediaTime * 1000);
        if (last !== undefined) gaps.push(time-last);
        // The first presented frame crossing 1s can be late. Record the
        // actual boundary and counter, never assume exactly 60 frames.
        if (startup) steady.push(time-last);
        else if (frame.mediaTime >= 1) {
            const q = v.getVideoPlaybackQuality();
            startup = [Math.round(frame.mediaTime*1000), q.totalVideoFrames, q.droppedVideoFrames];
        }
        last = time;
        callbacks++;
        v.requestVideoFrameCallback(observe);
    }
    v.requestVideoFrameCallback(observe);
    await v.play();
    await ended;
    const canvas = document.createElement("canvas");
    const ctx = canvas.getContext("2d");
    ctx.drawImage(v, 0, 0, 160, 90);
    const pixels = ctx.getImageData(0,0,160,90).data;
    const q = v.getVideoPlaybackQuality();
    gaps.sort((a,b) => a-b);
    const qms = p => gaps.length ? Math.round(gaps[Math.ceil(gaps.length*p)-1]*100)/100 : null;
    steady.sort((a,b) => a-b);
    const steady_p99_ms = steady.length ? Math.round(steady[Math.ceil(steady.length*.99)-1]*100)/100 : null;
    const report = {sizes,callbacks,startup,after42,steady_p99_ms,
        steady_max_ms:steady.length ? Math.round(steady.at(-1)*100)/100 : null,
        callback_p95_ms:qms(.95),callback_p99_ms:qms(.99),width:v.videoWidth,height:v.videoHeight,ms:Math.round(1000*v.currentTime),
        checksum:pixels.reduce((h,v)=>Math.imul(h^v,16777619)>>>0,2166136261),
        total:q.totalVideoFrames, dropped:q.droppedVideoFrames,
        bright:pixels.some((x,i)=>i%4===0 && x>180), dark:pixels.some((x,i)=>i%4===0 && x<50)};
    await fetch("result", {method:"POST",body:JSON.stringify(report)});
  } catch { await fetch("result", {method:"POST",body:"{}"}); }
})();
</script>'''


def validate(result, trace, codec='h264', native=False, dimensions=None, software=False, minute=False):
    if minute and (codec != 'vp9' or not native or dimensions or
                   type(result.get('after42')) is not int or not 42000 <= result['after42'] < 60000):
        raise ValueError('O teste VP9 não confirmou apresentação após 42 segundos')
    if software and (native or dimensions):
        raise ValueError('O controle por software requer o mesmo perfil sem janela')
    if dimensions:
        if not native or codec != 'vp9' or result.get('sizes') != dimensions:
            raise ValueError('A página não apresentou a sequência de resoluções VP9')
        frames = [f'probook_ffmpeg vp9 gecko {size} vulkan' for size in dimensions for _ in range(30)]
        width, height = map(int, dimensions[-1].split('x'))
        duration = 1000 * len(dimensions)
    else:
        backend = 'gecko 1920x1080 vulkan' if native else 'vulkan 1920x1080 yuv420p'
        if software:
            backend = 'software 1920x1080 yuv420p'
        frames = [f'probook_ffmpeg {codec} {backend}']*(3600 if minute else 300)
        width, height, duration = 1920, 1080, 60000 if minute else 5000
    if (result.get('width') != width or result.get('height') != height or
            result.get('ms') != duration or result.get('total') != len(frames) or
            not result.get('bright') or not result.get('dark') or
            not 0 <= result.get('dropped',len(frames)) < len(frames)):
        raise ValueError('Reprodução incompleta ou sem pixels válidos')
    lines = [line for line in trace.splitlines() if line.startswith('probook_ffmpeg ')]
    if lines != frames:
        raise ValueError(f'Firefox sem comprovação de {len(frames)} quadros Vulkan ({len(lines)} registros)')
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


def run(executable, libraries, clip, desktop=None, direct=False, dimensions=None, metrics=None, software=False, bridge=False, minute=False):
    prefix = '/'+secrets.token_hex(16)+'/'
    page = prefix + ('?adaptive' if dimensions else '')
    received = Event()
    started = Event()
    meter = efficiency.PlaybackMeter()
    result = {}
    content = clip.read_bytes()

    class Handler(BaseHTTPRequestHandler):
        def log_message(self, *args):
            pass

        def do_GET(self):
            if self.path not in (page,prefix+'clip'):
                return self.send_error(404)
            if self.path != page:
                started.set()
            body = PAGE if self.path == page else content
            self.send_response(200)
            self.send_header('Content-Type','text/html' if self.path == page else ('video/webm' if clip.suffix == '.webm' else 'video/mp4'))
            self.send_header('Content-Length',str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def do_POST(self):
            length = int(self.headers.get('Content-Length','0'))
            if self.path != prefix+'result' or not 0 < length < 1024:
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
        native = desktop is not None
        if native:
            with (profile/'user.js').open('a') as prefs:
                for key, value in [('enabled', True), ('force-enabled', True), ('prefer-system-ffmpeg', True),
                                   ('direct-export.enabled', direct)]:
                    print(f'user_pref("media.hardware-video-decoding-vulkan.{key}", {json.dumps(value)});',
                          file=prefs)
        env = dict(desktop if native else os.environ, LD_LIBRARY_PATH=str(libraries), PROBOOK_VIDEO_TRACE='1',
                   PROBOOK_VIDEO_FIXED='0', PROBOOK_VIDEO_SOFTWARE=str(int(software)), PROBOOK_VIDEO_CPU_SPLIT='0',
                   PROBOOK_VIDEO_STAGE='0', PROBOOK_VIDEO_BRIDGE=str(int(bridge)),
                   PROBOOK_VP9_BUNDLED='0', MOZ_LOG='FFmpegVideo:5,Dmabuf:4' if native else 'FFmpegVideo:5')
        url = f'http://127.0.0.1:{server.server_port}{page}'
        log = profile/'playback.log'
        with log.open('w') as output, subprocess.Popen(
                [executable,*([] if native else ['-headless']),'-no-remote','-profile',profile,url],
                env=env,start_new_session=True,stdout=output,stderr=subprocess.STDOUT) as process:
            Thread(target=server.serve_forever,daemon=True).start()
            try:
                next_sample = 0
                deadline = time.monotonic() + (100 if minute else 45)
                while time.monotonic() < deadline:
                    if metrics is not None and started.is_set() and time.monotonic() >= next_sample:
                        meter.sample(process.pid)
                        next_sample = time.monotonic() + .25
                    if received.wait(.1) or process.poll() is not None:
                        break
                if not received.is_set():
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
        dropped = validate(result, trace, 'vp9' if dimensions else clip.stem, native, dimensions, software, minute)
        result.update(efficiency.phases(result))
        del result['startup']
        if not result.get('callbacks') or result.get('callback_p99_ms') is None:
            raise ValueError('Sem intervalos de apresentação do vídeo')
        route = ('direct' if direct else 'copy') if native else 'adaptive'
        if software:
            route = 'software'
            if any(key in trace for key in ('probook_transfer ', 'probook_cost ', 'probook_output ')):
                raise ValueError('O controle por software passou pelo caminho adaptativo')
        info = {} if native or software else efficiency.choices(trace, 300)
        if bridge:
            route = 'bridge'
            info.update(efficiency.bridge_counts(trace, 300))
            print(f"Firefox {clip.stem} Vulkan, {info['surface_imports']} importações e "
                  f"{info['surface_reuses']} reutilizações", flush=True)
        elif 'probook_bridge ' in trace:
            raise ValueError('O controle ativou um segundo dispositivo Vulkan')
        if metrics is not None:
            metrics.append(dict(clip=clip.stem, route=route, **result, **meter.report(), **info))
        if native or software:
            return result, trace
        if trace.count('Create a video data from a shmem image=') != 300:
            raise ValueError('O Gecko perdeu imagens compartilhadas')
        print(f"Firefox {clip.stem} 1080p60, descartes {dropped}, separação UV adaptativa "
              f"GPU {info['gpu_frames']} CPU {info['cpu_frames']}, p99 {info['transfer_p99_us']} us",
              flush=True)
        return result, trace


def benchmark(executable, libraries, clip, metrics):
    # Same video, private libraries, headless compositor, and logging in both
    # passes. Hardware compositing is a separate Weston comparison.
    reference, _ = run(executable, libraries, clip, metrics=metrics, software=True)
    trial, _ = run(executable, libraries, clip, metrics=metrics)
    if reference['checksum'] != trial['checksum']:
        raise ValueError('Pixels finais divergiram entre software e transferência adaptativa')
    print(f"{clip.stem} CPU aproximada da sessão em ms, software "
          f"{metrics[-2]['session_cpu_ms']}, adaptativo {metrics[-1]['session_cpu_ms']}", flush=True)
