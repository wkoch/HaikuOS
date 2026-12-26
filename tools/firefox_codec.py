"""Private FFmpeg for the native Haiku Firefox. No system-wide codec changes."""
from pathlib import Path
import os
import re
import json
import shutil
import subprocess
import tarfile
import tempfile

if __package__:
    from . import efficiency, vulkan_video as vk
else:
    import efficiency, vulkan_video as vk

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT/'video/firefox'
VERSION = '9.1'
ARCHIVE = f'ffmpeg-{VERSION}.tar.xz'
SHA = '1a4d394ae63d190a526cd052eb4415c156b5c5e2df37efab41a7de0b8fde2433'
LIBS = ('libavcodec.so.63','libavutil.so.61')


def prepare(work, cache, fetch):
    path = fetch(cache, ARCHIVE, f'https://ffmpeg.org/releases/{ARCHIVE}', SHA)
    headers = fetch(cache, vk.HEADERS+'.tar.gz',
                    f'https://codeload.github.com/KhronosGroup/Vulkan-Headers/tar.gz/refs/tags/v{vk.VERSION}',
                    vk.DIGEST)
    for file in (path,headers):
        with tarfile.open(file) as tar:
            tar.extractall(work,filter='data')
    source = work/'ffmpeg'
    (work/f'ffmpeg-{VERSION}').rename(source)
    subprocess.run(['git','apply',SOURCE/'ffmpeg.patch',SOURCE/'vulkan.patch'],cwd=source,check=True)
    shutil.copyfile(SOURCE/'ProBookCPU.h',source/'libavutil/ProBookCPU.h')
    shutil.copyfile(SOURCE/'ProBookVulkan.h',source/'libavutil/ProBookVulkan.h')
    shutil.copyfile(SOURCE/"ProBookExternal.h",source/"libavutil/ProBookExternal.h")
    shutil.copyfile(SOURCE/"ProBookWire.h",source/"libavutil/ProBookWire.h")
    vk.shader(source/'libavutil','split')
    vk.shader(source/'libavutil','split','byte_edges')
    shutil.copyfile(SOURCE/'ProBookAdaptive.h',source/'libavcodec/ProBookAdaptive.h')
    shutil.copyfile(SOURCE/'ProBookBridge.h',source/'libavcodec/ProBookBridge.h')
    shutil.copyfile(SOURCE/'ProBookVideo.h',source/'libavcodec/ProBookVideo.h')


def build(work, cache, fetch, log, sdk=None):
    work.mkdir()
    prepare(work,cache,fetch)
    target = 'haiku' if sdk else 'linux'
    with log.open('w') as stream:
        command = ['bash',ROOT/'tools/firefox-codec.sh',target,sdk or '-',work/vk.HEADERS/'include']
        result = subprocess.run(command,cwd=work,stdout=stream,stderr=subprocess.STDOUT)
    if result.returncode:
        raise RuntimeError(f'Compilação do FFmpeg falhou em {log}\n'+log.read_text()[-1200:])
    dest = work/'codec'
    dest.mkdir()
    for name in LIBS:
        file = work/target/name.split('.')[0]/name
        deps = subprocess.check_output(['readelf','-d',file],text=True)
        if name.startswith('libavutil') and '[libdrm.so' not in deps:
            raise ValueError('FFmpeg sem suporte ao DRM')
        if sdk and ('[libroot.so]' not in deps or 'libc.so.6' in deps):
            raise ValueError('FFmpeg não foi vinculado ao Haiku')
        shutil.copyfile(file,dest/name)
    config = (work/target/'config_components.h').read_text()
    for codec in ('H264','HEVC','VP9'):
        if f'#define CONFIG_{codec}_VULKAN_HWACCEL 1' not in config.splitlines():
            raise ValueError('Codec Vulkan ausente na compilação')
    shutil.copyfile(work/'ffmpeg/COPYING.LGPLv2.1',dest/'FFmpeg-LGPL')
    return dest


def sample(dest):
    encoder = {
        'h264': ['libx264'],
        'hevc': ['libx265', '-x265-params', 'log-level=error:pools=2'],
        'vp8': ['libvpx', '-deadline', 'realtime'],
        'av1': ['libaom-av1', '-usage', 'realtime', '-cpu-used', '8'],
        'vp9': ['libvpx-vp9', '-deadline', 'realtime'],
    }[dest.stem]
    flags = [] if dest.suffix == '.webm' else ['-movflags', '+faststart']
    subprocess.run(['ffmpeg','-v','error','-nostdin','-f','lavfi','-i',
                    'testsrc2=duration=2:size=640x360:rate=30','-c:v',*encoder,
                    '-threads','3','-pix_fmt','yuv420p',*flags,dest],
                   timeout=60,check=True)
    return dest


def packets_for(folder, codec, path):
    flags = [] if codec == 'vp9' else ['-bsf:v',codec+'_mp4toannexb']
    subprocess.run(['ffmpeg','-nostdin','-y','-v','error','-i',path,'-map','0:v:0',
                    '-c','copy',*flags,'-f','tee','[f=framecrc]sizes|[f=data]packets'],
                   cwd=folder,check=True,timeout=60)


def stage_surface(work, video):
    # Public FFmpeg headers plus the configuration generated for the guest.
    (video/'firefox').mkdir()
    shutil.copyfile(SOURCE/'Surface.cpp', video/'firefox/Surface.cpp')
    shutil.copyfile(SOURCE/'Transport.h', video/'firefox/Transport.h')
    shutil.copyfile(work/vk.HEADERS/'include/vulkan/vulkan.h', video/'vulkan/vulkan.h')
    for lib in ('libavcodec', 'libavutil'):
        (video/lib).mkdir()
        for header in (work/'ffmpeg'/lib).glob('*.h'):
            shutil.copyfile(header, video/lib/header.name)
    shutil.copyfile(work/'haiku/libavutil/avconfig.h', video/'libavutil/avconfig.h')
    for name in ('h264.mp4', 'hevc.mp4', 'vp9.webm'):
        clip = sample(work/name)
        folder = video/'samples'/clip.stem
        folder.mkdir(parents=True)
        packets_for(folder, clip.stem, clip)


def build_surface(folder, syntax_only=False):
    flags = ['-Llinux/libavcodec','-Llinux/libavutil','-lavcodec','-lavutil','-ldl','-o','surface']
    if syntax_only:
        # Generate avconfig.h against the pinned sources, even on CI hosts
        # without Vulkan or the matching FFmpeg development packages.
        (folder/'linux').mkdir()
        subprocess.run([folder/'ffmpeg/configure','--disable-all','--disable-autodetect',
                        '--disable-x86asm','--disable-network','--disable-doc'],
                       cwd=folder/'linux', stdout=subprocess.DEVNULL, check=True)
        flags = ['-fsyntax-only']
    subprocess.run(['g++','-O2','-std=c++17','-Wall','-Wextra','-Werror',
                    '-Wno-missing-field-initializers','-Isrc','-Ilinux','-Iffmpeg',
                    '-I'+vk.HEADERS+'/include', SOURCE/'Surface.cpp', *flags],
                   cwd=folder, check=True)


def library_path(folder):
    # Test our build first, keeping any Vulkan validation layer dependencies.
    return os.pathsep.join(filter(None, (str(folder/'codec'), os.getenv('LD_LIBRARY_PATH'))))


def present_surface(folder, codec, packets, reference):
    env = dict(os.environ, LD_LIBRARY_PATH=library_path(folder),
               PROBOOK_VIDEO_TRACE='1')
    env.pop('PROBOOK_SURFACE_FRESH', None)
    for mode in ([], ['--shared'], ['--verify-shared'], ['--ipc'], ['--verify-ipc']):
        result = subprocess.run([folder/'surface', codec, *mode], input=packets, cwd=folder,
                                capture_output=True, env=env, timeout=90)
        verify = mode in (['--verify-shared'], ['--verify-ipc'])
        expected = reference if verify else [line.rsplit(' ',1)[0] for line in reference]
        if (result.returncode or b'Validation Error' in result.stderr or
                (not verify and b'probook_transfer' in result.stderr) or
                b'probook_output' in result.stderr or result.stdout.decode().splitlines() != expected):
            raise ValueError(f'Falha Vulkan {codec} {mode} rc={result.returncode} ' +
                             result.stderr.decode()[-700:] + result.stdout.decode()[:150])
        if mode in (['--ipc'], ['--verify-ipc']):
            matches = re.findall(rb'^surface_cache frames=(\d+) imports=(\d+) reuse=(\d+) descriptors=(\d+)$',
                                 result.stderr, re.M)
            if len(matches) != 1:
                raise ValueError('Sem contagem de importações entre processos')
            frames, imports, reuse, descriptors = map(int, matches[0])
            if (frames != len(reference) or imports + reuse != frames or descriptors != imports*2 or
                    not imports or not reuse):
                raise ValueError(f'Contadores de importação inválidos para {codec} {mode}')
            if not verify:
                print(f'{codec} IPC, {imports} importações, {reuse} reutilizações, {descriptors} descritores')
    print(f'{codec} {len(reference)} superfícies apresentadas com um e dois dispositivos Vulkan, inclusive entre processos, '
          'pixels importados conferidos em passagem separada', flush=True)


def verify_cpu_stage(trace, count):
    if (trace.splitlines().count('probook_unpack staged') != count or
            any(s in trace for s in ('probook_scratch ', 'probook_transfer ', 'probook_unpack host'))):
        raise ValueError('Separação UV no buffer de transferência incompleta')


def transfer_env(folder, mode):
    env = dict(os.environ, LD_LIBRARY_PATH=library_path(folder), PROBOOK_VIDEO_TRACE=str(int(mode != 'quiet')),
               PROBOOK_VIDEO_BRIDGE=str(int(mode == 'bridge')),
               PROBOOK_VIDEO_SOFTWARE=str(int(mode == 'software')),
               PROBOOK_VIDEO_FIXED=str(int(mode not in ('adaptive','planes_adaptive','bridge','quiet'))),
               PROBOOK_VIDEO_STAGE=str(int(mode in ('staged','cpu_staged','planes_staged'))),
               PROBOOK_VIDEO_CPU_SPLIT=str(int(mode in ('cpu_split','cpu_staged'))))
    for key in ('TEST_SHARED_IMAGE','TEST_PLANES','TEST_ALLOW_PADDING'):
        env.pop(key, None)
    if mode not in ('software','vulkan'):
        env['TEST_SHARED_IMAGE'] = '1'
    if mode.startswith('planes'):
        env['TEST_PLANES'] = '1'
    if mode == 'cpu_split':
        env['TEST_ALLOW_PADDING'] = '1'
    return env


def verify_bridge_fallback(folder, reference):
    # Link only this standalone decoder with a consumer refusing the first image.
    subprocess.run(['cc','-Wall','-Werror','-Ilinux','-Iffmpeg',ROOT/'tests/firefox_video.c',
                    ROOT/'tests/bridge_reject.c','-Llinux/libavcodec','-Llinux/libavutil',
                    '-lavcodec','-lavutil','-Wl,--export-dynamic-symbol=av_probook_import',
                    '-o','refuse'], cwd=folder, check=True)
    with (folder/'packets').open('rb') as src:
        run = subprocess.run([folder/'refuse','vp9'], stdin=src, cwd=folder,
                             env=transfer_env(folder, 'bridge'), capture_output=True,
                             text=True, timeout=90, check=True)
    events = [row for row in run.stderr.splitlines()
              if row.startswith(('probook_test ', 'probook_bridge '))]
    if (events != ['probook_test refused', 'probook_bridge fallback']
            or 'Validation Error' in run.stderr or run.stdout.splitlines() != reference):
        raise ValueError('Falha na recuperação após recusa da superfície VP9')
    efficiency.choices(run.stderr, 300)
    print('VP9 recuperado após uma recusa de importação, 300/300 quadros e tempos conferem')


def compare(folder, codec, path, surfaces=False):
    packets_for(folder, codec, path)
    reference = []
    for mode in ('software','vulkan','cpu_split','cpu_staged','staged','shared',
                 'planes','planes_staged','adaptive','planes_adaptive','bridge','quiet'):
        backend = 'software' if mode == 'software' else 'vulkan'
        env = transfer_env(folder, mode)
        with (folder/'packets').open('rb') as src:
            run = subprocess.run([folder/'test',codec],stdin=src,env=env,cwd=folder,
                                 capture_output=True,text=True,timeout=90,check=True)
        rows = run.stdout.splitlines()
        logs = run.stderr.splitlines()
        if mode == 'quiet':
            if 'probook_' in run.stderr or rows != reference or 'Validation Error' in run.stderr:
                raise ValueError('Saída adaptativa sem diagnóstico divergente em '+codec)
            continue
        if mode == 'bridge':
            efficiency.bridge_counts(run.stderr, 300)
        if mode in ('adaptive','planes_adaptive','bridge'):
            efficiency.choices(run.stderr, 300, separate=mode == 'planes_adaptive')
        if 'Validation Error' in run.stderr:
            raise ValueError('O validador Vulkan encontrou um erro em '+mode)
        if mode in ('shared','staged','planes','planes_staged'):
            views = efficiency.transfers(logs, 300)
            if not 0 < views['view_pairs_reused'] < 300:
                raise ValueError('Sem reciclagem das vistas de vídeo em '+mode)
            path_name = 'direct' if mode in ('shared','planes') else 'staged'
            if logs.count('probook_transfer '+path_name) != 300 or 'probook_scratch' in run.stderr:
                raise ValueError('Transferência pela GPU incompleta')
        if mode in ('planes','planes_staged') and logs.count('probook_output planes') != 300:
            raise ValueError('Planos separados ausentes')
        if mode == 'cpu_staged':
            verify_cpu_stage(run.stderr, 300)
        if mode == 'cpu_split' and (logs.count('probook_scratch 1036800') != 1 or 'probook_transfer' in run.stderr):
            raise ValueError('Caminho de contingência UV incorreto')
        if mode in ('shared','cpu_split','cpu_staged','staged') and logs.count('probook_output single') != 300:
            raise ValueError('O alocador de imagem não foi usado em todos os quadros')
        trace = f'probook_ffmpeg {codec} {backend} 1920x1080 yuv420p'
        if len(rows) != 300 or logs.count(trace) != 300:
            raise ValueError(f'Caminho {codec} {backend} incompleto ou sem aceleração')
        if backend == 'software':
            reference = rows
        elif reference != rows:
            raise ValueError('Pixels ou tempos divergentes em '+codec)
    if surfaces:
        present_surface(folder, codec, (folder/'packets').read_bytes(), reference)
        if codec == 'vp9':
            verify_bridge_fallback(folder, reference)
    print(f'{codec} 300/300 quadros e tempos conferem após a transferência para o Firefox',flush=True)



def measure_ipc(folder):
    """Wall time and child CPU, including both devices and the compositor."""
    import resource
    import statistics
    import time

    def cpu_ms():
        usage = resource.getrusage(resource.RUSAGE_CHILDREN)
        return 1000*(usage.ru_utime + usage.ru_stime)

    env = dict(os.environ, LD_LIBRARY_PATH=library_path(folder), PROBOOK_VIDEO_TRACE='1')
    timings = [[], []]
    reference = None
    for trial in range(7):
        for cached in ((0,1) if trial % 2 == 0 else (1,0)):
            if cached:
                env.pop('PROBOOK_SURFACE_FRESH', None)
            else:
                env['PROBOOK_SURFACE_FRESH'] = '1'
            with (folder/'packets').open('rb') as packets:
                before = cpu_ms()
                start = time.monotonic()
                run = subprocess.run([folder/'surface','vp9','--ipc'], stdin=packets, env=env,
                                     cwd=folder, capture_output=True, text=True, timeout=90, check=True)
                elapsed = 1000*(time.monotonic()-start)
                active = cpu_ms()-before
            if reference is None:
                reference = run.stdout
            rows = re.findall(r'^surface_cache frames=300 imports=(\d+) reuse=(\d+) descriptors=(\d+)$',
                              run.stderr, re.M)
            if (len(rows) != 1 or run.stdout != reference or len(run.stdout.splitlines()) != 300 or
                    'Validation Error' in run.stderr or 'probook_transfer' in run.stderr):
                raise ValueError('Apresentação IPC incompleta')
            imports, reuse, fds = map(int, rows[0])
            if imports+reuse != 300 or not imports or fds != 2*imports or bool(cached) != bool(reuse):
                raise ValueError('Contadores de reutilização incorretos')
            if trial:
                timings[cached].append((active, elapsed, imports))
    for name, samples in zip(('fresh','cache'), timings):
        cpu, wall, imports = (statistics.median(v) for v in zip(*samples))
        print(f'VP9 IPC {name}, 6 passagens, medianas CPU {cpu:.1f} ms, '
              f'tempo {wall:.1f} ms, importações {imports:g}', flush=True)
    return timings


def measure_transfer(folder):
    """Compare CPU time with the same VP9 packets, excluding hashing and presentation."""
    import resource
    import statistics

    def cpu_ms():
        t = resource.getrusage(resource.RUSAGE_CHILDREN)
        return 1000*(t.ru_utime + t.ru_stime)

    for allocation in ('private', 'shared'):
        times = [[], []]
        routes = set()
        for trial in range(6):
            for cpu in (trial % 2, 1 - trial % 2):
                env = dict(os.environ, LD_LIBRARY_PATH=library_path(folder), TEST_SHARED_IMAGE='1',
                           PROBOOK_VIDEO_TRACE='1', PROBOOK_VIDEO_SOFTWARE='0',
                           PROBOOK_VIDEO_FIXED='1', PROBOOK_VIDEO_STAGE='0', PROBOOK_VIDEO_CPU_SPLIT=str(cpu))
                with (folder/'packets').open('rb') as packets:
                    start = cpu_ms()
                    run = subprocess.run([folder/'test','vp9',allocation],stdin=packets,env=env,
                                         cwd=folder,capture_output=True,text=True,timeout=90,check=True)
                    elapsed = cpu_ms()-start
                logs = run.stderr.splitlines()
                if (logs.count('probook_ffmpeg vp9 vulkan 1920x1080 yuv420p') != 300 or
                        logs.count('probook_output single') != 300):
                    raise ValueError('Medição VP9 incompleta')
                if cpu:
                    if logs.count('probook_scratch 1036800') != 1:
                        raise ValueError('Separação por CPU ausente')
                else:
                    paths = [line for line in logs if line.startswith('probook_transfer ')]
                    if len(paths) != 300:
                        raise ValueError('Separação por GPU incompleta')
                    if logs.count('probook_import rejected') > 5:
                        raise ValueError('Tentativas repetidas de importar memória incompatível')
                    routes.update(paths)
                if trial:
                    times[cpu].append(elapsed)
        if len(routes) != 1 or not routes <= {'probook_transfer direct','probook_transfer staged'}:
            raise ValueError('Caminho de memória mudou durante a medição')
        gpu, old = (round(statistics.median(values)) for values in times)
        print(f'VP9 {allocation} {routes.pop()}, CPU em ms (separação CPU {old}, GPU {gpu})',flush=True)


def adaptive_vp9(folder, surfaces=False):
    # Independent keyframes at each resolution change, same decoder context.
    sizes = []
    packets = []
    # 854 leaves a two-byte luma tail and three-byte chroma tails.
    # 426 leaves a single chroma byte. Guard the padding after both.
    dimensions = ['640x360', '1280x720', '640x360', '854x480', '426x240', '640x360']
    count = 30 * len(dimensions)
    for index, size in enumerate(dimensions):
        clip = folder/f'vp9-{index}.webm'
        subprocess.run(['ffmpeg','-nostdin','-y','-v','error','-f','lavfi','-i',
                        f'testsrc2=duration=1:size={size}:rate=30','-pix_fmt','yuv420p',
                        '-threads','3','-c:v','libvpx-vp9','-deadline','realtime',clip],
                       cwd=folder,timeout=60,check=True)
        subprocess.run(['ffmpeg','-nostdin','-v','error','-y','-i',clip,'-map','0:v:0',
                        '-c','copy','-f','tee','[f=framecrc]sizes|[f=data]packets'],
                       cwd=folder,timeout=60,check=True)
        packets.append((folder/'packets').read_bytes())
        for line in (folder/'sizes').read_text().splitlines():
            if not line.startswith('#'):
                fields = line.split(',')
                fields[1] = fields[2] = str(len(sizes))
                sizes.append(','.join(fields))
    (folder/'sizes').write_text('\n'.join(sizes)+'\n')
    frames = []
    for mode in ('software','vulkan','cpu_staged','shared','staged','planes',
                 'planes_staged','adaptive','planes_adaptive','bridge'):
        software = mode == 'software'
        env = transfer_env(folder, mode)
        run = subprocess.run([folder/'test','vp9'],input=b''.join(packets),env=env,cwd=folder,
                             capture_output=True,timeout=60,check=True)
        if b'Validation Error' in run.stderr or b'Validation Error' in run.stdout:
            raise ValueError('O validador Vulkan encontrou um erro na troca de resolução VP9')
        rows = run.stdout.decode().splitlines()
        if [line.split()[:2] for line in rows] != [[str(i),dimensions[i//30]] for i in range(count)]:
            raise ValueError('Sequência VP9 incompleta na troca de resolução')
        if mode == 'cpu_staged':
            verify_cpu_stage(run.stderr.decode(), count)
        if mode == 'bridge':
            if efficiency.bridge_counts(run.stderr.decode(), count)['surface_imports'] < len(dimensions):
                raise ValueError('A troca de resolução não renovou as importações')
        if mode in ('adaptive','planes_adaptive','bridge'):
            decision = efficiency.choices(run.stderr.decode(), count, separate=mode == 'planes_adaptive')
            if len(decision['choices']) < len(dimensions):
                raise ValueError('Faltou recalibrar ao mudar de resolução')
        if mode in ('shared','staged','planes','planes_staged'):
            views = efficiency.transfers(run.stderr.decode().splitlines(), count)
            if views['view_pairs_created'] < len(dimensions) or not views['view_pairs_reused']:
                raise ValueError('Ciclo de vida incorreto das vistas durante a troca de resolução')
            tag = b'probook_transfer direct' if mode in ('shared','planes') else b'probook_transfer staged'
            transfers = [line for line in run.stderr.splitlines()
                         if line.startswith((b'probook_transfer ', b'probook_scratch '))]
            if transfers != [tag]*count:
                raise ValueError('VP9 perdeu o caminho de transferência na troca de resolução')
        if software:
            frames = rows
        elif frames != rows or run.stderr.count(b'probook_ffmpeg vp9 vulkan ') != count:
            raise ValueError('VP9 divergiu na troca de resolução')
    if surfaces:
        present_surface(folder, 'vp9', b''.join(packets), frames)
    print(f'VP9 adaptativo 360p → 720p → 360p → 480p → 240p → 360p, {count}/{count} quadros e tempos conferem',flush=True)
    return dimensions


def adaptive_webm(folder, dimensions):
    # Keep every keyframe and packet. One video element, no source reload.
    playlist = folder/'changes.txt'
    playlist.write_text(''.join(f'file vp9-{i}.webm\n' for i in range(len(dimensions))))
    clip = folder/'vp9-adaptive.webm'
    subprocess.run(['ffmpeg','-nostdin','-v','error','-y','-f','concat','-i',playlist,
                    '-c','copy',clip],cwd=folder,check=True,timeout=60)
    return clip


if __name__ == '__main__':
    import argparse
    import firefox_playback
    import ffvpx
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--firefox", metavar="EXE", help="Testar reprodução no Firefox Linux")
    parser.add_argument("--ffvpx", action="store_true",
                        help="Recompilar FFVPX em cópia temporária do Firefox e exigir VP9 Vulkan")
    parser.add_argument("--measure-ipc", action="store_true",
                        help="Comparar VP9 entre processos com e sem reutilização em Linux")
    parser.add_argument("--measure-transfer", action="store_true",
                        help="Comparar tempo de CPU na transferência VP9 em Linux")
    parser.add_argument("--surfaces", action="store_true",
                        help="Apresentar superfícies FFmpeg pela fila Vulkan em Linux")
    parser.add_argument("--webrender", action="store_true",
                        help="Comparar exportação direta e cópia DRM no Firefox Linux com Weston")
    parser.add_argument("--bridge", action="store_true",
                        help="Testar no Firefox um consumidor Vulkan em outro dispositivo lógico")
    parser.add_argument("--minute-vp9", type=Path, metavar="JSON",
                        help="Comparar 60 s de VP9 contínuo em duas rotas do Gecko no Weston")
    parser.add_argument("--metrics", type=Path, help="Salvar métricas por clipe em JSON")
    args = parser.parse_args()
    if args.measure_ipc:
        args.surfaces = True
    if args.minute_vp9:
        if not args.firefox:
            parser.error("--minute-vp9 requer --firefox")
        if args.metrics and args.minute_vp9.resolve() == args.metrics.resolve():
            parser.error("Use arquivos distintos para --minute-vp9 e --metrics")
    if args.metrics and not args.firefox:
        parser.error("--metrics requer --firefox")
    metrics = [] if args.metrics else None
    bridges = []
    if args.bridge and not (args.metrics and args.ffvpx):
        parser.error("--bridge requer --metrics, --ffvpx e --firefox")
    if args.webrender and not args.firefox:
        parser.error("--webrender requer --firefox")
    if args.ffvpx and not args.firefox:
        parser.error("--ffvpx requer --firefox")
    import radeon_lab
    import video_samples
    cache = radeon_lab.probook.CACHE/'radeon'
    cache.mkdir(exist_ok=True,parents=True)
    with tempfile.TemporaryDirectory(dir=cache) as tmp:
        folder = Path(tmp)/'build'
        log = radeon_lab.probook.OUT/'ffmpeg-linux.log'
        log.parent.mkdir(exist_ok=True,parents=True)
        build(folder,cache,radeon_lab.fetch,log)
        subprocess.run(['cc','-Wall','-Werror','-Ilinux','-Iffmpeg',ROOT/'tests/firefox_video.c',
                        '-Llinux/libavcodec','-Llinux/libavutil','-lavcodec','-lavutil','-o','test'],
                       cwd=folder,check=True)
        if args.surfaces:
            vk.stage(folder/'src', cache, radeon_lab.fetch)
            build_surface(folder)
            subprocess.run([folder/'surface','--ipc-check'], timeout=30, check=True,
                           env=dict(os.environ, LD_LIBRARY_PATH=library_path(folder)))
        original = args.firefox
        if args.ffvpx:
            binary = Path(args.firefox).resolve(strict=True)
            if not (binary.parent/'libxul.so').is_file() or not (binary.parent/ffvpx.LIB).is_file():
                raise ValueError("Use o executável real da instalação do Firefox")
            private = Path(tmp)/'firefox'
            shutil.copytree(binary.parent, private, symlinks=True)
            library = ffvpx.build(Path(tmp)/'mozilla',cache,radeon_lab.fetch,
                                  log.with_name('ffvpx-linux.log'),binary.parent)
            (private/ffvpx.LIB).unlink()
            shutil.copyfile(library/ffvpx.LIB,private/ffvpx.LIB)
            args.firefox = private/binary.name
        for file in video_samples.generate(folder,include_hevc=True):
            if file.stem != 'av1':
                compare(folder,file.stem,file,args.surfaces)
                if args.measure_ipc and file.stem == 'vp9':
                    measure_ipc(folder)
                if args.measure_transfer and file.stem == 'vp9':
                    measure_transfer(folder)
            if args.firefox and (file.stem in ('h264', 'hevc') or (args.ffvpx and file.stem == 'vp9')):
                if metrics is not None:
                    firefox_playback.benchmark(args.firefox, folder/'codec', file, metrics)
                    if args.bridge:
                        result, _ = firefox_playback.run(args.firefox, folder/'codec', file,
                                                         metrics=bridges, bridge=True)
                        if result['checksum'] != metrics[-1]['checksum']:
                            raise ValueError('A entrega Vulkan alterou os pixels da página')
                else:
                    firefox_playback.run(args.firefox, folder/'codec', file)
            if args.webrender and file.stem != 'av1':
                import webrender
                webrender.compare(firefox_playback.run, original, folder/'codec', file, metrics=metrics)
        if args.minute_vp9:
            import webrender
            rows = webrender.minute(firefox_playback.run, original, folder/'codec', folder/'vp9.webm')
            efficiency.summary(rows)
            args.minute_vp9.write_text(json.dumps(dict(schema=1, playback=rows), indent=2)+'\n')
        dimensions = adaptive_vp9(folder,args.surfaces)
        if args.webrender:
            webrender.compare(firefox_playback.run, original, folder/'codec',
                              adaptive_webm(folder, dimensions), dimensions, metrics)

        if args.metrics:
            args.metrics.write_text(json.dumps(dict(schema=1, playback=metrics, bridge=bridges), indent=2)+'\n')
            print('Métricas em', args.metrics)
