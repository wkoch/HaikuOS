"""Private FFmpeg for the native Haiku Firefox. No system-wide codec changes."""
from pathlib import Path
import os
import shutil
import subprocess
import tarfile
import tempfile

if __package__:
    from . import vulkan_video as vk
else:
    import vulkan_video as vk

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT/'video/firefox'
VERSION = '9.0.1'
ARCHIVE = f'ffmpeg-{VERSION}.tar.xz'
SHA = 'cf38e0e28c7e5605942c4a77755349b0145804a397af37eb1fb4c77cb237f635'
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
    subprocess.run(['git','apply',SOURCE/'ffmpeg.patch'],cwd=source,check=True)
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


def compare(folder, codec, path):
    flags = [] if codec == 'vp9' else ['-bsf:v',codec+'_mp4toannexb']
    subprocess.run(['ffmpeg','-nostdin','-y','-v','error','-i',path,'-map','0:v:0',
                    '-c','copy',*flags,'-f','tee','[f=framecrc]sizes|[f=data]packets'],
                   cwd=folder,check=True,timeout=60)
    reference = []
    for mode in ('software','vulkan','shared'):
        backend = 'software' if mode == 'software' else 'vulkan'
        env = dict(os.environ,LD_LIBRARY_PATH=str(folder/'codec'),
                   PROBOOK_VIDEO_SOFTWARE=str(int(backend == 'software')),PROBOOK_VIDEO_TRACE='1')
        env.pop('TEST_SHARED_IMAGE', None)
        if mode == 'shared':
            env['TEST_SHARED_IMAGE'] = '1'
        with (folder/'packets').open('rb') as src:
            run = subprocess.run([folder/'test',codec],stdin=src,env=env,cwd=folder,
                                 capture_output=True,text=True,timeout=90,check=True)
        rows = run.stdout.splitlines()
        if mode == 'shared' and run.stderr.splitlines().count('probook_output single') != 300:
            raise ValueError('O alocador de imagem não foi usado em todos os quadros')
        trace = f'probook_ffmpeg {codec} {backend} 1920x1080 yuv420p'
        if len(rows) != 300 or run.stderr.splitlines().count(trace) != 300:
            raise ValueError(f'Caminho {codec} {backend} incompleto ou sem aceleração')
        if backend == 'software':
            reference = rows
        elif reference != rows:
            raise ValueError('Pixels ou tempos divergentes em '+codec)
    print(f'{codec} 300/300 quadros e tempos conferem após a transferência para o Firefox',flush=True)



def adaptive_vp9(folder):
    # Independent keyframes at each resolution change, same decoder context.
    sizes = []
    packets = []
    dimensions = ['640x360', '1280x720', '640x360']
    for index, size in enumerate(dimensions):
        clip = folder/f'vp9-{index}.webm'
        subprocess.run(['ffmpeg','-nostdin','-v','error','-f','lavfi','-i',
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
    for software in (True,False):
        env = dict(os.environ,LD_LIBRARY_PATH=str(folder/'codec'),
                   PROBOOK_VIDEO_SOFTWARE=str(int(software)),PROBOOK_VIDEO_TRACE='1')
        env.pop('TEST_SHARED_IMAGE',None)
        run = subprocess.run([folder/'test','vp9'],input=b''.join(packets),env=env,cwd=folder,
                             capture_output=True,timeout=60,check=True)
        rows = run.stdout.decode().splitlines()
        if [line.split()[:2] for line in rows] != [[str(i),dimensions[i//30]] for i in range(90)]:
            raise ValueError('Sequência VP9 incompleta na troca de resolução')
        if software:
            frames = rows
        elif frames != rows or run.stderr.count(b'probook_ffmpeg vp9 vulkan ') != 90:
            raise ValueError('VP9 divergiu na troca de resolução')
    print('VP9 adaptativo 360p → 720p → 360p, 90/90 quadros e tempos conferem',flush=True)


if __name__ == '__main__':
    import argparse
    import firefox_playback
    import ffvpx
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--firefox", metavar="EXE", help="Testar reprodução no Firefox Linux")
    parser.add_argument("--ffvpx", action="store_true",
                        help="Recompilar FFVPX em cópia temporária do Firefox e exigir VP9 Vulkan")
    args = parser.parse_args()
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
                compare(folder,file.stem,file)
            if args.firefox and (file.stem in ('h264', 'hevc') or (args.ffvpx and file.stem == 'vp9')):
                firefox_playback.run(args.firefox, folder/'codec', file)
        adaptive_vp9(folder)
