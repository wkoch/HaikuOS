"""Compare Linux Vulkan Video to software. No GPU is needed by the CI unit tests."""
import argparse
from functools import lru_cache
from pathlib import Path
import re
import statistics
import subprocess
import tempfile
import zlib

if __package__:
    from . import video_samples, vulkan_video, radeon_lab
else:
    import video_samples, vulkan_video, radeon_lab


def composition_crc(nv12, frame):
    # Independent CPU reference. Cache the common YUV tuples of the scroll clip.
    @lru_cache(maxsize=65536)
    def pixel(y, u, v, overlay):
        y, u, v = (y-16)*298, u-128, v-128
        c = [max(0, min(255, (y+d+128)//256)) for d in (459*v,-55*u-136*v,541*u)]
        if overlay:
            c = [(a+3*b+2)//4 for a,b in zip(c,(18,26,34))]
        return int.from_bytes(bytes(c+[255]),'little')

    hashes = bytearray()
    for y in range(1080):
        uv = 1920 * (1080+y//2)
        checksum = 2166136261
        for x in range(1920):
            if 1013 <= y <= 1019 and 96 <= x < 1824:
                c = 0xffb4d214 if x < 96 + 432*(frame+1) else 0xffa0a0a0
            else:
                i = uv + (x & ~1)
                c = pixel(nv12[1920*y+x],nv12[i],nv12[i+1],992 <= y < 1040 and 80 <= x < 1840)
            checksum = ((checksum ^ c)*16777619) & 0xffffffff
        hashes.extend(checksum.to_bytes(4,'little'))
    return zlib.crc32(hashes)


def verify_clip(compose=False):
    data = subprocess.check_output(['ffmpeg', '-nostdin', '-v', 'error', '-hwaccel', 'none',
                                    '-i', vulkan_video.STREAM, '-pix_fmt', 'nv12', '-f', 'rawvideo', '-'],
                                   timeout=30)
    size = 1920 * 1080 * 3 // 2
    if len(data) != 4*size or [zlib.crc32(data[i:i+size]) for i in range(0, len(data), size)] != vulkan_video.CRC:
        raise ValueError('Referência NV12 incorreta')
    if compose and [composition_crc(data[i*size:(i+1)*size],i) for i in range(4)] != vulkan_video.COMPOSE:
        raise ValueError('Referência de composição incorreta')


def frames(text):
    rows = [line.split(',') for line in text.splitlines() if line and not line.startswith('#')]
    if '#dimensions 0: 1920x1080' not in text or '#tb 0: 1/60' not in text or len(rows) != 300:
        raise ValueError('Fluxo diferente de 300 quadros Full HD a 60 Hz')
    for index, row in enumerate(rows):
        if (len(row) != 6 or list(map(int, row[:5])) != [0,index,index,1,3110400]
                or not re.fullmatch('[0-9a-f]{32}', row[-1].strip())):
            raise ValueError(f'Quadro inválido em {index}')
    return [row[-1].strip() for row in rows]


def decode(path, gpu, download):
    args = ['ffmpeg','-nostdin','-nostats','-loglevel','info','-xerror','-benchmark']
    if gpu:
        args += ['-init_hw_device','vulkan=amd:AMD','-hwaccel','vulkan',
                 '-hwaccel_device','amd','-hwaccel_output_format','vulkan','-c:v',path.stem]
    else:
        args += ['-hwaccel','none']
    args += ['-threads','4','-i',path,'-an','-fps_mode','passthrough']
    if download:
        if gpu:
            args += ['-vf','hwdownload,format=nv12,format=yuv420p']
        args += ['-pix_fmt','yuv420p','-f','framemd5','-']
    else:
        args += ['-f','null','-']
    result = subprocess.run(args, capture_output=True, timeout=90, text=True)
    if result.returncode:
        raise RuntimeError(result.stderr[-1200:])
    if download:
        return frames(result.stdout)
    if gpu and 'Video: wrapped_avframe, vulkan' not in result.stderr:
        raise ValueError('Saída sem superfícies Vulkan')
    bench = re.search(r'bench: utime=([.0-9]+)s stime=([.0-9]+)s', result.stderr)
    if not bench or not re.search(r'frame=\s*300\s', result.stderr):
        raise ValueError('Medição incompleta')
    return round(sum(map(float,bench.groups()))*1000)


def check(path):
    if decode(path,False,True) != decode(path,True,True):
        raise ValueError('Os pixels divergem em '+path.name)
    # Time separate runs. The GPU path keeps the output on the GPU.
    times = [[decode(path,gpu,False) for gpu in (False,True)] for _ in range(3)]
    cpu, gpu = map(statistics.median, zip(*times))
    print(f'{path.stem} 300/300 1920x1080 60 fps. CPU em ms (software {cpu}, Vulkan {gpu})')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--samples', type=Path, help='Reutilizar diretório de amostras locais')
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument('--reference', action='store_true', help='Conferir NV12 e composição em software')
    mode.add_argument('--native', action='store_true', help='Testar o decodificador C++ do Haiku')
    args = parser.parse_args()
    verify_clip(args.native or args.reference)
    if args.reference:
        print('Referências NV12 e RGBA conferem nos quatro quadros.')
        raise SystemExit(0)
    with tempfile.TemporaryDirectory() as tmp:
        if args.native:
            test = vulkan_video.compile_native(Path(tmp),radeon_lab.probook.CACHE/'radeon',radeon_lab.fetch)
            for option in ('--library','--caps'):
                status = subprocess.run([test,option],timeout=10).returncode
                if status:
                    raise SystemExit(status)
            for option in ('--decode','--compose','--present'):
                status = subprocess.run([test,option],timeout=30).returncode
                if status:
                    raise SystemExit(status)
            raise SystemExit(0)
        paths = ([args.samples/name for name in ('h264.mp4','hevc.mp4','vp9.webm','av1.webm')]
                 if args.samples else video_samples.generate(tmp, include_hevc=True))
        for path in paths:
            check(path)
