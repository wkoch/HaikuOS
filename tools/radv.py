"""Build the Haiku Vulkan driver with video codecs using the port's patches."""
from pathlib import Path
import json
import shutil
import subprocess
import tarfile

PORT = '1803163f444748d9bd59812967ebd21892b3328a'
ARCHIVES = {
    'port': ('haiku-amdgpu-'+PORT+'.tar.gz',
             'https://codeload.github.com/hans2294/haiku-amdgpu/tar.gz/'+PORT,
             '0ed7d7d59588165419209d946c1821d373903a096a34d4c3de14dcf02f0a94ed'),
    'mesa': ('mesa-26.2.6.tar.xz', 'https://archive.mesa3d.org/mesa-26.2.6.tar.xz',
             'b9436b3e1a8be76fbd4823dc884f90596ab7c6ac5e1867a305e66ffccfb31a92'),
    'drm': ('libdrm-2.4.134.tar.xz', 'https://dri.freedesktop.org/libdrm/libdrm-2.4.134.tar.xz',
            'ac5e74d157830eb8bee44c6a6bf3ad49774ef0dd2a72bdad74a8f20308b52a95'),
}


def stage(work, target):
    entries = json.loads((work/'build/compile_commands.json').read_text())
    commands = [entry['command'] for entry in entries if entry['file'].endswith('/radv_physical_device.c')]
    if not commands or not all(all('-DVIDEO_CODEC_'+codec+'DEC=1' in line
                                   for codec in ('H264','H265','VP9','AV1')) for line in commands):
        raise ValueError('RADV sem os codecs solicitados')
    target.mkdir()
    driver = 'libvulkan_radeon.so'
    subprocess.run(['llvm-strip','--strip-unneeded',work/'build/src/amd/vulkan'/driver,
                    '-o',target/driver], check=True)
    deps = subprocess.check_output(['readelf','-d',target/driver],text=True)
    if '[libroot.so]' not in deps or '[libdrm_amdgpu.so]' not in deps or 'libc.so.6' in deps:
        raise ValueError('RADV não foi vinculado ao Haiku')
    shutil.copyfile(work/'port/LICENSE',target/'port-license')
    shutil.copyfile(work/'mesa/docs/license.rst',target/'mesa-license')
    metadata = (work/'port/port/packages/mesa_radeon.PackageInfo').read_text()
    metadata = metadata.replace('26.2.6-1','26.2.6-2').replace('Mesa with radeonsi and RADV',
                                                              'Mesa with radeonsi and RADV Video')
    metadata = metadata[:metadata.index('packager')] + (
        'packager "ProBook Haiku"\nvendor "ProBook Haiku"\n'
        'copyrights {\n "1999-2026 the Mesa authors"\n "2026 hans2294"\n}\n'
        'licenses {\n "MIT"\n "port-license"\n "mesa-license"\n}\n') + metadata[metadata.index('provides {'):]
    (target/'mesa.PackageInfo').write_text(metadata)


def build(work, cache, fetch, sysroot, output):
    work.mkdir()
    for name, record in ARCHIVES.items():
        archive = fetch(cache, *record)
        with tarfile.open(archive) as tar:
            # All source archives have one top-level directory.
            top = tar.next().name.split('/')[0]
            tar.extractall(work, filter='data')
        (work/top).rename(work/name)
    sdk = work/'root/boot/system'
    sdk.mkdir(parents=True)
    with tarfile.open(sysroot) as tar:
        tar.extractall(sdk, filter='data')
    patches = work/'port/patches'
    for dest, source in [('mesa','mesa'),('drm','libdrm'),('.','haiku')]:
        options = ['--include=src/libs/compat/linuxkpi/include/linuxkpi/uapi.h'] if dest == '.' else []
        for patch in sorted((patches/source).glob('*.patch')):
            subprocess.run(['git','apply',*options,patch.absolute()],cwd=work/dest,check=True)
    log = output/'radv-build.log'
    with log.open('w') as stream:
        result = subprocess.run(['bash',Path(__file__).resolve().with_name('radv-build.sh')],
                                cwd=work, stdout=stream, stderr=subprocess.STDOUT)
    if result.returncode:
        raise RuntimeError(f'Falha ao compilar o RADV em {log}\n'+log.read_text()[-1200:])
    stage(work,work.parent/'radv')
