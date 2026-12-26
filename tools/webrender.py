"""Trace Gecko's native Vulkan/DRM path in a private Wayland session."""
from collections import Counter
from contextlib import contextmanager
import os
from pathlib import Path
import re
import subprocess
import tempfile
import time


def verify(trace, direct, count=300):
    route = 'direct export' if direct else 'copy'
    descriptors = re.findall(r'\[VULKAN\] DRM descriptor: ([^\r\n]+)', trace)
    if 'Vulkan FFmpeg init successful' not in trace or len(descriptors) != count or any(
            not d.endswith(', '+route) for d in descriptors):
        raise ValueError(f'Inicialização ou entrega incompleta via {route}')
    if direct and any(d != 'nb_objects=1, nb_layers=2, direct export' for d in descriptors):
        raise ValueError(f'Gecko não confirmou {count} descritores DRM por {route}')
    if any(s in trace for s in ('probook_transfer ', 'probook_output ', 'probook_scratch ',
                                'shmem image=', 'GetVideoFrameSurface failed',
                                'av_hwframe_map (Vulkan->DRM) failed',
                                'DMA_BUF_IOCTL_IMPORT_SYNC_FILE failed')):
        raise ValueError('Transferência intermediária ou erro de sincronização')
    # UIDs are recycled. Match multiplicities, not just the set of surfaces.
    def ids(thread, method, suffix=''):
        pattern = (r'^\['+thread+r'[^\n]*?\]: [VD]/Dmabuf [^\n]*?DMABufSurfaceYUV::'
                   +method+r'\(\) UID (\d+)'+suffix+r'$')
        return Counter(re.findall(pattern, trace, re.MULTILINE))

    serialized = ids('RDD ', 'Serialize')
    imported = ids(r'(?:Parent|GPU) \d+: Compositor', 'ImportSurfaceDescriptor')
    if sum(serialized.values()) != count or imported != serialized:
        raise ValueError('Superfícies diferentes entre o decodificador e o compositor')
    if direct and ids('RDD ', 'UpdateYUVData', ' copy 0') != serialized:
        raise ValueError('O decodificador não confirmou entrega sem cópia')
    renderer = r'(?:Parent|GPU) \d+: Renderer'
    y = ids(renderer, 'CreateTexture', ' plane 0')
    uv = ids(renderer, 'CreateTexture', ' plane 1')
    if not y or y != uv or y - imported:
        raise ValueError('Faltam texturas NV12 correspondentes no renderizador')
    return sum(y.values())


@contextmanager
def weston():
    # No access to the user's desktop or persistent Firefox profile.
    with tempfile.TemporaryDirectory() as directory:
        env = dict(os.environ, XDG_RUNTIME_DIR=directory, WAYLAND_DISPLAY='pb-wayland',
                   MOZ_ENABLE_WAYLAND='1')
        env.pop('DISPLAY', None)
        env.pop('WAYLAND_SOCKET', None)
        cmd = ['weston', '--backend=headless', '--renderer=gl', '--shell=kiosk-shell.so',
               '--socket=pb-wayland', '--width=1920', '--height=1080', '--no-config', '--idle-time=0']
        log = Path(directory)/'weston.log'
        with log.open('w') as out, subprocess.Popen(cmd, env=env, stdout=out, stderr=out) as server:
            try:
                for _ in range(100):
                    if server.poll() is not None:
                        break
                    if (Path(directory)/'pb-wayland').is_socket():
                        yield env
                        return
                    time.sleep(.05)
                raise RuntimeError('Falha no Weston ' + log.read_text(errors='replace')[-500:])
            finally:
                if server.poll() is None:
                    server.terminate()
                    try:
                        server.wait(timeout=5)
                    except subprocess.TimeoutExpired:
                        server.kill()


def compare(playback, executable, libraries, clip, dimensions=None, metrics=None):
    count = 30 * len(dimensions) if dimensions else 300
    results = []
    # Reverse the order on a second pass to expose cache and load effects.
    routes = (False, True) if metrics is None else (False, True, True, False)
    for i, direct in enumerate(routes):
        with weston() as env:
            result, trace = playback(executable, libraries, clip, env, direct, dimensions, metrics)
        textures = verify(trace, direct, count)
        if metrics is not None:
            metrics[-1].update(texture_pairs=textures, trial=1+i//2)
        route = 'exportação direta' if direct else 'cópia na GPU'
        print(f'Gecko {clip.stem} {route}, {count} importações, {textures} pares de texturas, '
              f'{result["dropped"]} descartes, {result["steady_dropped"]} após o início', flush=True)
        results.append(result['checksum'])
    if len(set(results)) != 1:
        raise ValueError('A amostra final divergiu entre a cópia e a exportação direta')


def minute(playback, executable, libraries, clip):
    """Remux twelve copies into one continuous stream, with no seek or source change."""
    if __package__:
        from .video_samples import minute_vp9
    else:
        from video_samples import minute_vp9
    video = minute_vp9(clip)
    rows = []
    for direct in (True, False):
        with weston() as env:
            result, trace = playback(executable, libraries, video, env, direct,
                                     metrics=rows, minute=True)
        textures = verify(trace, direct, 3600)
        rows[-1].update(clip='vp9-minute', texture_pairs=textures)
        print(f"VP9 60 s {rows[-1]['route']}, 3600 importações, {textures} pares de texturas, "
              f"{result['dropped']} descartes, maior intervalo estável {result['steady_max_ms']} ms",
              flush=True)
    if rows[0]['checksum'] != rows[1]['checksum']:
        raise ValueError('A amostra final divergiu entre as duas rotas de um minuto')
    return rows
