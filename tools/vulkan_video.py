"""Stage only the C headers and a pinned, locally generated H.264 test vector."""
from pathlib import Path
import hashlib
import re
import shutil
import subprocess
import struct
import tempfile
import tarfile

ROOT = Path(__file__).resolve().parents[1]
VERSION = '1.4.321'
HEADERS = f'Vulkan-Headers-{VERSION}'
DIGEST = '7c1874f9186d9e7d5245e279cdccaa77a66ed8f52871b428630aeb771dc7623c'
STREAM = ROOT/'video/scroll.h264'
COMPOSE = [0x9e1e22c5, 0x5b890871, 0x0b8c4859, 0x114070b2]
CRC = [0x98ade048, 0x6008a8b1, 0x353eb58f, 0x40b75ec7]


def shader(folder, name, variant=None):
    with tempfile.TemporaryDirectory() as tmp:
        binary = Path(tmp)/'kernel.spv'
        flags = ['-D'+variant.upper()] if variant else []
        subprocess.run(['glslangValidator',*flags,'-V','--target-env','vulkan1.2',
                        ROOT/'video'/(name+'.comp'),'-o',binary],check=True)
        subprocess.run(['spirv-val','--target-env','vulkan1.2',binary],check=True)
        words = [f'0x{word:08x}' for word, in struct.iter_unpack('<I',binary.read_bytes())]
        if variant:
            name += '_'+variant
        with (folder/(name+'.h')).open('w') as out:
            print('static const uint32_t pb_'+name+'[] = {', file=out)
            for i in range(0,len(words),8):
                print(','.join(words[i:i+8])+',',file=out)
            print('};',file=out)


def slices(stream):
    if hashlib.sha256(stream).hexdigest() != '666c53858a48ec8e77570433f1d23bf91f2f0e400ed2d7caf96cd64ec8cb8d44':
        raise ValueError('Amostra incompatível com os parâmetros H.264')
    return [b'\0\0\1'+nal for nal in re.split(b'\x00\x00\x00?\x01', stream)
            if nal and nal[0] & 31 in (1, 5)]


def stage(folder, cache, fetch):
    archive = fetch(cache, HEADERS+'.tar.gz',
                    f'https://codeload.github.com/KhronosGroup/Vulkan-Headers/tar.gz/refs/tags/v{VERSION}', DIGEST)
    folder.mkdir()
    with tarfile.open(archive) as tar:
        for member in tar:
            if not member.isfile() or not member.name.startswith(HEADERS+'/include/'):
                continue
            relative = member.name.split('/', 2)[-1]
            if not re.fullmatch(r'vk_video/\w+\.h|vulkan/(vulkan_core|vk_platform)\.h', relative):
                continue
            path = folder/relative
            path.parent.mkdir(exist_ok=True)
            path.write_bytes(tar.extractfile(member).read())
    shader(folder,'compose')
    shader(folder,'compose','present')
    shutil.copyfile(ROOT/'video/Present.inc', folder/'Present.inc')
    shutil.copyfile(ROOT/'video/Compose.inc', folder/'Compose.inc')
    shutil.copyfile(ROOT/'video/Decode.cpp', folder/'Decode.cpp')
    with (folder/'Scroll.h').open('w') as header:
        frames = slices(STREAM.read_bytes())
        for n, data in enumerate(frames):
            print('static const uint8_t slice%d[] = {' % n, file=header)
            for i in range(0, len(data), 24):
                print(','.join(map(str, data[i:i+24]))+',', file=header)
            print('};', file=header)
        print('static const Frame clip[] = {', file=header)
        for n, crc in enumerate(CRC):
            print(f'    {{slice{n}, sizeof(slice{n}), {crc}u, {COMPOSE[n]}u}},', file=header)
        print('};', file=header)


def compile_native(work, cache, fetch):
    source = work/'src'
    cache.mkdir(parents=True,exist_ok=True)
    stage(source,cache,fetch)
    test = work/'probook-video'
    subprocess.run(['g++','-std=c++17','-O2','-Wall','-Wextra','-Werror',
                    '-Wno-missing-field-initializers','-I',source,source/'Decode.cpp',
                    '-ldl','-o',test],check=True)
    return test
