"""Rebuild only Firefox's bundled codec library for the Radeon lab."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import os
import re
import shutil
import subprocess
import sys

FIREFOX = ('firefox-161.0.source.tar.xz',
           'https://archive.mozilla.org/pub/firefox/releases/161.0/source/firefox-161.0.source.tar.xz',
           'c649de11e4dc6266bc905ce4b33eb8672a1947c2e210ec53dce285cb86296a5a')
VPX = ('libvpx-1.13.1.tar.gz', 'https://codeload.github.com/webmproject/libvpx/tar.gz/refs/tags/v1.13.1',
       '00dae80465567272abd077f59355f95ac91d7809a2d3006f9ace2637dd429d14')
LIB = 'libmozavcodec.so'
PATCH = Path(__file__).resolve().parents[1]/'video/firefox/ffvpx.patch'


def symbols(lib):
    output = subprocess.check_output(['nm','-D','--defined-only',lib],text=True)
    return {line.split()[-1].split('@')[0] for line in output.splitlines()
            if line.split()[-2] != 'A'}


def check_registry(original, modified):
    script = Path(__file__).resolve().parents[1]/'tests/ffvpx_registry.py'

    def registry(lib, bundled):
        env = dict(os.environ, LD_LIBRARY_PATH=str(original.parent), PROBOOK_VP9_BUNDLED=bundled)
        return subprocess.check_output([sys.executable,script,lib],env=env,text=True,timeout=10).splitlines()

    reference = registry(original, '0')
    vp9 = {'decode vp9','decode libvpx-vp9'}
    expected = [name for name in reference if name not in vp9]
    if not vp9.issubset(reference) or registry(modified,'0') != expected or registry(modified,'1') != reference:
        raise ValueError('Registro FFVPX incompatível ou falha na restauração do VP9')
    print(f'FFVPX preservou {len(expected)} entradas e restaurou as duas de VP9 sob demanda.')


def build(work, cache, fetch, log, libs, sdk=None):
    work.mkdir()
    tree = work/'firefox-161.0'
    media = tree/'media'
    third = tree/'third_party'
    ff = media/'ffvpx'
    codec = ff/'libavcodec'
    dav = third/'dav1d'
    config = media/'libdav1d'
    parts = ['media/ffvpx','media/libdav1d','media/libopus/include','media/libogg/include',
             'media/libvorbis/include','third_party/aom/aom','third_party/dav1d']
    if sdk:
        parts.extend('gfx/webrender_bindings/RenderCompositorSWGL.'+ext for ext in ('h', 'cpp'))
    else:
        parts.append('media/libvpx/libvpx/vpx')
    subprocess.run(['tar','-xf',fetch(cache,*FIREFOX),'-C',work,
                    *['firefox-161.0/'+part for part in parts]],check=True)
    subprocess.run(['git','apply',PATCH],cwd=tree,check=True)
    cc = ['clang']
    flags = ['-std=gnu11','-O2','-fPIC','-Wno-deprecated-declarations','-Wno-pointer-sign','-Wno-switch']
    if sdk:
        subprocess.run(['tar','-xf',fetch(cache,*VPX),'-C',work,'libvpx-1.13.1/vpx'],check=True)
        cc += ['--target=x86_64-unknown-haiku',f'--sysroot={sdk}',f'-B{sdk}/boot/system/develop/lib']
        flags += ['-DXP_HAIKU']
        vpx = work/'libvpx-1.13.1'
        link = ['-l:libvpx.so.8']
    else:
        vpx = media/'libvpx/libvpx'
        link = ['-l:libvpx.so.12','-lm']
    jobs = []
    objects = []

    def add(source, args, depth=None):
        obj = work/(str(len(jobs))+'.o')
        objects.append(obj)
        extra = [f'-DBITDEPTH={depth}'] if depth else []
        jobs.append([*args,*extra,'-o',obj,source])

    # Read the pinned x86_64 lists as data. Keep VP9 encoders and parsers.
    fc = cc + flags + ['-c','-DHAVE_AV_CONFIG_H','-DXP_UNIX','-DHAVE_64BIT_BUILD',
                       '-include','libavutil_visibility.h']
    fc += ['-I'+str(p) for p in (ff,codec,media/'libopus/include',vpx,media/'libvorbis/include',
                                 media/'libogg/include',third/'dav1d/include',third/'aom')]
    fa = ['nasm','-f','elf64','-DPIC','-P',ff/'config_unix64.asm',
          f'-I{ff}/',f'-I{codec}/x86/',f'-I{ff}/libavutil/x86/']
    for folder, stop in [(codec,'if CONFIG["MOZ_SYSTEM_AV1"]'),(codec/'bsf','LOCAL_INCLUDES'),
                         (codec/'x86','LOCAL_INCLUDES')]:
        listing = (folder/'moz.build').read_text().split(stop)[0]
        for name in re.findall(r"^\s*'([a-z0-9_]+\.(?:c|asm))'",listing,re.M):
            add(folder/name,fa if name.endswith('.asm') else fc)
    add(codec/'x86/simple_idct10.asm',fa)

    dc = cc + flags + ['-c','-DMOZ_DAV1D_ASM','-DSTACK_ALIGNMENT=16','-DDAV1D_API=',
                       '-DHAVE_UNISTD_H=1','-DHAVE_POSIX_MEMALIGN=1']
    if sdk:
        # Include the BSD header once before dav1d defines its own ALIGN.
        header = work/'dav-haiku.h'
        header.write_text('#include <sys/param.h>\n#undef ALIGN\n')
        dc += ['-include',header]
    dc += ['-I'+str(p) for p in (config,dav,dav/'include',dav/'include/dav1d',dav/'src')]
    da = ['nasm','-f','elf64','-DHAVE_AVX512ICL=1','-Dprivate_prefix=dav1d',
          f'-I{dav}/src/',f'-I{config}/asm/x86_64/linux/']
    listing = (config/'moz.build').read_text()
    for depth in (8,16):
        for name in re.findall(r"'([a-z0-9_]+_tmpl\.c)'",listing):
            add(dav/'src'/name,dc,depth)
    listing += (config/'asm/moz.build').read_text()
    for name in sorted(set(re.findall(r"^\s*'[^']*/dav1d/src/((?:x86/)?[a-z0-9_]+\.(?:asm|c))'",listing,re.M))):
        add(dav/'src'/name,da if name.endswith('.asm') else dc)

    exports = (codec/'avcodec.symbols').read_text().split('#')[0].splitlines()
    version = work/'ffvpx.ver'
    version.write_text(LIB+' { global: '+'; '.join(exports)+'; local: *; };\n')
    with log.open('w') as out:
        def run(args):
            subprocess.run(args,stdout=out,stderr=subprocess.STDOUT,check=True)
        with ThreadPoolExecutor(int(os.environ.get('RADV_JOBS','6'))) as pool:
            list(pool.map(run,jobs))
        run(cc+['-shared',f'-Wl,-z,defs,-soname,{LIB},--version-script={version}',f'-L{libs}',
                *objects,'-lgkcodecs','-lmozavutil',*link,'-o',work/LIB])
    if symbols(libs/LIB) != symbols(work/LIB):
        raise ValueError('A ABI exportada pelo FFVPX diverge da biblioteca original')
    dest = work/'ffvpx'
    dest.mkdir()
    subprocess.run(['llvm-strip','--strip-unneeded',work/LIB,'-o',dest/LIB],check=True)
    if not sdk:
        check_registry(libs/LIB,dest/LIB)
    shutil.copyfile(dav/'COPYING',dest/'dav1d-license')
    shutil.copyfile(ff/'COPYING.LGPLv2.1',dest/'ffvpx-license')
    return dest
