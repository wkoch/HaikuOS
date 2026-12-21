"""Build a separate live nightly. Never install experimental port packages on beta6."""
import argparse
import base64
import json
import os
from pathlib import Path
import re
import shutil
import socket
import subprocess
import tempfile
import time
import zipfile

if __package__:
    from . import browser, check_compositor, check_controller, media, probook, verify, vulkan_video, radv, firefox_codec, ffvpx
else:
    import browser, check_compositor, check_controller, media, probook, verify, vulkan_video, radv, firefox_codec, ffvpx


def sources(lock):
    revision = lock['revision']
    tag = lock['port']
    if not isinstance(revision, int) or not 60102 <= revision < 1000000 or not re.fullmatch(r'v\d+\.\d+', tag):
        raise ValueError('Revisão ou versão do porte inválida')
    if (len(lock['extra']) != 1 or not re.fullmatch('[a-f0-9]{64}', lock['repo_sha256'])
            or not all(re.fullmatch(r'libffi-[0-9.]+-\d+-x86_64\.hpkg', name)
                       and re.fullmatch('[a-f0-9]{64}', digest)
                       for name, digest in lock['extra'].items())):
        raise ValueError('Dependência do Firefox ausente ou inválida')
    if not re.fullmatch('[a-f0-9]{40}', lock['source']):
        raise ValueError('Fonte da nightly inválida')
    archive = f'haiku-master-hrev{revision}-x86_64-anyboot.zip'
    files = {archive: (f'https://haiku-nightly.cdn.haiku-os.org/x86_64/{archive}',lock['zip_sha256'])}
    required = {'amdgpu_linux','amdgpu_firmware','libdrm','vulkan_loader','mesa_radeon'}
    for name, digest in lock['packages'].items():
        key = name.split('-')[0]
        if key not in required or not re.fullmatch(r'\w+-[\w.]+-\d+-x86_64\.hpkg',name):
            raise ValueError('Pacote inesperado no laboratório')
        required.remove(key)
        files[name] = (f'https://github.com/hans2294/haiku-amdgpu/releases/download/{tag}/{name}',digest)
    if required or not all(re.fullmatch('[0-9a-f]{64}', digest) for _,digest in files.values()):
        raise ValueError('Pacote ausente ou SHA-256 inválido')
    return files


def fetch(directory, name, url, digest):
    target = directory/name
    if not target.is_file():
        with tempfile.NamedTemporaryFile(dir=directory) as tmp:
            subprocess.run(['curl','--proto','=https','--proto-redir','=https','-fsSL','--retry','2',
                            '--max-time','1200','--max-filesize','1073741824',url,'-o',tmp.name],check=True)
            if probook.sha256(Path(tmp.name)) != digest:
                raise ValueError('SHA-256 incorreto em '+name)
            shutil.copyfile(tmp.name,target)
    if probook.sha256(target) != digest:
        raise ValueError('SHA-256 incorreto em '+name)
    return target


def guest(work, output, base, image, inputs, sysroot=False):
    firmware, mcopy = media.tools(probook.CACHE)
    script = 'radv-sysroot' if sysroot else 'lab-build' if base else 'lab-check'
    if not base:
        # A file: video in a separate file can taint the Canvas on readback.
        page = work/'lab-web.html'
        template = Path(__file__).with_name(page.name).read_text()
        for name in ('h264.mp4', 'hevc.mp4', 'vp9.webm', 'vp8.webm', 'av1.webm'):
            clip = firefox_codec.sample(work/name)
            uri = f'data:video/{clip.suffix[1:]};base64,' + base64.b64encode(clip.read_bytes()).decode('ascii')
            template = template.replace(f'"{name}"', f'"{uri}"')
        page.write_text(template)
        inputs = [page]
    drive = work/(script+'.fat')
    with drive.open('wb') as disk:
        disk.truncate((512 if script == "lab-build" else 320)*1024**2)
    subprocess.run(['mkfs.fat','-F32','-n','PROBOOK',drive],check=True)
    subprocess.run([mcopy,'-si',drive,Path(__file__).with_name(script+'.sh'),*inputs,'::'],check=True)
    kvm = os.access('/dev/kvm',os.R_OK|os.W_OK)
    cmd = ['qemu-system-x86_64','-machine','q35','-accel','kvm' if kvm else 'tcg',
           '-cpu',os.environ.get('KVM_CPU','host') if kvm else 'max','-m','4096','-smp','2',
           '-nic','none','-display','none','-monitor','unix:monitor,server=on,wait=off',
           '-qmp','unix:qmp,server=on,wait=off','-device','qemu-xhci','-device','usb-tablet',
           '-drive',f'if=pflash,format=raw,readonly=on,file={firmware}']
    if base:
        (work/'base.iso').symlink_to(base)
        cmd += ['-drive','format=raw,snapshot=on,file=base.iso','-drive',f'format=raw,file={drive.name}',
                '-drive',f'format=raw,file={image.name}']
    else:
        cmd += ['-drive',f'if=none,id=lab,format=raw,snapshot=on,file={image.name}',
                '-device','usb-storage,drive=lab,bootindex=1','-drive',f'format=raw,file={drive.name}']
    with subprocess.Popen(cmd,cwd=work) as vm:
        try:
            time.sleep(int(os.getenv('BOOT_WAIT','16' if kvm else '100')))
            with socket.socket(socket.AF_UNIX) as mon:
                mon.connect(str(work/'monitor'))
                mon.settimeout(.01)
                media.launch(mon, script+'.sh --vm', work,output,script)
                deadline = time.monotonic() + (75 if kvm else 360)
                painted = False
                if not base:
                    while vm.poll() is None and time.monotonic() < deadline:
                        try:
                            pixels = media.capture(mon,work,output/'lab-browser.ppm')
                        except (BrokenPipeError,ConnectionResetError):
                            break
                        if pixels.count(bytes.fromhex('c74991')) >= 80000:
                            painted = True
                            print('Firefox WebGL + Wasm + H.264 + HEVC + VP9 + VP8 + AV1 OK',flush=True)
                            break
                        time.sleep(1)
                vm.wait(timeout=120 if kvm else 600)
        finally:
            if vm.poll() is None:
                vm.kill()
    log = work/(script+'.log')
    subprocess.run([mcopy,'-i',drive,'::lab.log',log],check=True)
    shutil.copyfile(log,output/log.name)
    marker = 'LAB_BUILT' if base else 'LAB_CHECKED'
    if vm.returncode or log.read_text().splitlines()[-1:] != [marker]:
        raise RuntimeError(log.read_text()[-1050:])
    if not base and not painted:
        raise RuntimeError('Firefox não exibiu a amostra WebGL no Haiku')
    if sysroot:
        subprocess.run([mcopy,'-i',drive,'::sysroot.tar',work/'sysroot.tar'],check=True)
    print(script,'OK',flush=True)


def read_report(text):
    """Interpret only a complete, single boot. Never echo arbitrary report data."""
    lines = text.splitlines()
    if not lines or lines[-1] != 'LAB_REPORT' or lines.count('LAB_REPORT') != 1:
        raise ValueError('Relatório Radeon incompleto ou concatenado')

    def field(prefix):
        matches = [line for line in lines if line.startswith(prefix + ' ')]
        if len(matches) != 1:
            raise ValueError(f'Campo ausente ou duplicado em {prefix}')
        return matches[0]

    result = []
    if 'boot_guard present' in lines:
        result.append('Proteção de boot presente na coleta. Pode estar ativa durante o primeiro minuto.')
    library = field('sdma_library')
    render = field('sdma_render')
    status = field('sdma_exit')
    copies = [line for line in lines if line.startswith('sdma_copy ')]
    if library not in ('sdma_library ok', 'sdma_library unavailable'):
        raise ValueError('Estado desconhecido do libdrm')
    renoir = re.fullmatch(r'sdma_render device=1636 version=4\.[0-9]+ start=[1-9]\d* size=[1-9]\d* supported=1', render)
    if status == 'sdma_exit 0':
        if (library != 'sdma_library ok' or not renoir or copies != [
                'sdma_copy width=1920 height=1080 full=8294400 partial=2048 fences=2 pixels=ok']):
            raise ValueError('Resultado de cópia inconsistente para a Renoir')
        result.append('Renoir SDMA 4 confirmou a cópia Full HD e a atualização de dois cantos.')
    elif status == 'sdma_exit 77' and not copies:
        if library != 'sdma_library ok':
            result.append('Biblioteca AMDGPU indisponível ou incompleta.')
        elif render == 'sdma_render unavailable submitted=0':
            result.append('Interface de renderização indisponível. Nenhum comando enviado.')
        elif re.fullmatch(r'sdma_render device=[0-9a-f]{4} version=\d+\.\d+ start=\d+ size=\d+ supported=0', render):
            result.append('Dispositivo ou versão do motor sem suporte no teste.')
        else:
            raise ValueError('Estado de renderização inconsistente')
    elif status == 'sdma_exit 1' and copies == ['sdma_copy failed'] and renoir:
        result.append('Falha na preparação, execução ou conferência dos pixels.')
    else:
        raise ValueError('Teste de cópia inconclusivo')
    if any(re.match(r'gpu_renderer (llvmpipe|softpipe|swrast)\b', line, re.I) for line in lines):
        result.append('OpenGL por software.')
    elif 'gpu_gl_pixel ok' in lines:
        result.append('OpenGL devolveu o pixel esperado.')
    result.append('A cópia SDMA não mede a composição do Firefox nem a decodificação de vídeo.')
    if any(line.startswith('video_') for line in lines):
        lib = field('video_library')
        decoded = field('video_decode')
        code = field('video_exit')
        devices = [line for line in lines if line.startswith('video_device ')]
        caps_ids = [line for line in lines if line.startswith('video_caps_device ')]
        caps_lines = [line for line in lines if line.startswith('video_caps ')]
        separate = bool(caps_ids) or any(line.startswith('video_caps_exit ') for line in lines)
        if lib not in ('video_library ok','video_library unavailable') or (
                any(line != 'video_device 1636' for line in devices) or len(devices) > (1 if separate else 2)):
            raise ValueError('Dispositivo ou biblioteca de vídeo inconsistente')
        if separate:
            caps_status = field('video_caps_exit')
            caps = field('video_caps')
            if caps_status == 'video_caps_exit 0':
                if not caps.startswith("video_caps h264=") or caps_ids != ['video_caps_device 1636'] or lib != 'video_library ok':
                    raise ValueError('Dispositivo da consulta de vídeo inválido')
            elif caps_ids or (caps_status,caps) not in (
                    ('video_caps_exit 77','video_caps unavailable'),('video_caps_exit 1','video_caps failed')):
                raise ValueError('Estado de consulta de vídeo inconsistente')
        elif len(caps_lines) > 1 or (not caps_lines and len(devices) > 1):
            raise ValueError('Capacidades de vídeo duplicadas ou ausentes')
        if caps_lines:
            caps = caps_lines[0]
            if caps == 'video_caps unavailable':
                if not separate and devices:
                    raise ValueError('Capacidades de vídeo ausentes com dispositivo presente')
                result.append('Capacidades Vulkan Video indisponíveis neste boot.')
            elif separate and caps == 'video_caps failed':
                result.append('Falha ao consultar as capacidades Vulkan Video.')
            else:
                match = re.fullmatch(r'video_caps h264=([01]) h265=([01]) vp9=([01]) av1=([01])', caps)
                if not match or lib != 'video_library ok' or (not separate and not devices) or (
                        code == 'video_exit 0' and (len(devices) != (1 if separate else 2) or match[1] != '1')):
                    raise ValueError('Capacidades de vídeo inválidas')
                names = [name for name, flag in zip(('H.264', 'H.265', 'VP9', 'AV1'), match.groups()) if flag == '1']
                result.append('Codecs Vulkan Video expostos: ' + (', '.join(names) if names else 'nenhum') + '.')
        if devices and lib != 'video_library ok':
            raise ValueError('Biblioteca ausente com dispositivo de vídeo presente')
        if code == 'video_exit 77' and decoded == 'video_decode unavailable':
            result.append('Vulkan Video H.264 indisponível neste boot.')
        elif devices and lib == 'video_library ok' and code == 'video_exit 0' and (
                decoded == 'video_decode h264 1920x1080 idr=1 p=3 nv12_crc=ok'):
            result.append('Renoir decodificou 4 quadros H.264 Full HD via Vulkan Video. '
                          'Os pixels conferem. Esta sonda não testa o Firefox.')
        elif code == 'video_exit 1' and decoded == 'video_decode failed':
            result.append('Falha no teste Vulkan Video H.264.')
        else:
            raise ValueError('Teste de vídeo inconsistente')
    if any(line.startswith('compose_') for line in lines):
        state = field('compose_exit')
        summary = field('compose_result')
        gpu = [line for line in lines if line.startswith('compose_device ')]
        if gpu and (gpu != ['compose_device 1636'] or field('video_library') != 'video_library ok'):
            raise ValueError('Dispositivo de composição inconsistente')
        if state == 'compose_exit 0' and gpu and (
                summary == 'compose_result h264 1920x1080 frames=4 rgba=ok readback=4320'):
            result.append('Composição Vulkan fora da tela validada em 4 quadros Full HD na Renoir. '
                          'A conferência leu 4320 bytes por quadro.')
        elif state == 'compose_exit 77' and summary == 'compose_result unavailable':
            result.append('Composição Vulkan indisponível neste boot.')
        elif state == 'compose_exit 1' and summary == 'compose_result failed':
            result.append('Falha no teste de composição Vulkan.')
        else:
            raise ValueError('Teste de composição inconsistente')
    return result


def prepare(lock, kit):
    probook.stage(lock, kit, lab=True)
    check_controller.check(kit, sanitize=True)


def run(check_only=False):
    lock = json.loads((probook.ROOT/'radeon-lab.json').read_text())
    files = sources(lock)
    if check_only:
        with tempfile.TemporaryDirectory() as tmp:
            prepare(lock, Path(tmp)/'kit')
            test = vulkan_video.compile_native(Path(tmp),probook.CACHE/'radeon',fetch)
            firefox_codec.prepare(Path(tmp),probook.CACHE/"radeon",fetch)
            firefox_codec.build_surface(Path(tmp), syntax_only=True)
            if subprocess.run([test,'--decode','external.h264'],timeout=5).returncode != 2:
                raise ValueError('O teste Vulkan deve recusar entradas externas')
        return
    stable = probook.validate(json.loads(probook.LOCK.read_text()))
    artifacts = probook.OUT/'media'
    verify.check_artifacts(artifacts,stable)
    cache = probook.CACHE/'radeon'
    cache.mkdir(exist_ok=True,parents=True)
    output = probook.OUT/'radeon-lab'
    output.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(dir=cache) as temp:
        work = Path(temp)
        image = work/'probook-radeon-lab.img'
        inputs = [Path(__file__).with_name('lab-report.sh')]
        for name, (url, digest) in files.items():
            file = fetch(cache,name,url,digest)
            if name.endswith('.zip'):
                with zipfile.ZipFile(file) as z:
                    entry = z.getinfo(file.with_suffix('.iso').name)
                    if not 300_000_000 < entry.file_size < 3_000_000_000:
                        raise ValueError('Tamanho inválido da mídia')
                    with z.open(entry) as src, image.open('xb') as dst:
                        shutil.copyfileobj(src,dst)
            else:
                inputs.append(file)
        browser.stage(work,probook.CACHE,stable['branch'])
        for name, digest in lock['extra'].items():
            shutil.copyfile(browser.fetch(probook.CACHE/'browser',stable['branch'],name,digest),
                            work/'browser'/name)
        inputs.append(work/'browser')
        kit = work/'kit'
        prepare(lock, kit)
        vulkan_video.stage(work/'video', cache, fetch)
        check_compositor.stage(work/'video', fetch)
        inputs.extend((kit, work/'video'))
        for prefix in ('tools','reader','gpu','teclado'):
            inputs.extend(artifacts.glob(f'probook_{prefix}-*.hpkg'))
        builder = work/'builder.img'
        shutil.copyfile(image,builder)
        # Obtain headers and link libraries from this exact nightly in an
        # isolated VM. The snapshot and dummy disk are discarded after export.
        sdk = work/'sdk'
        sdk.mkdir()
        empty = sdk/'empty.img'
        empty.write_bytes(bytes(1024*1024))
        driver = next(file for file in inputs if file.name.startswith('libdrm-'))
        deps = [work/'browser'/name for name in ('firefox-161.0-1-x86_64.hpkg','libvpx-1.13.1-1-x86_64.hpkg')]
        guest(sdk,output,builder,empty,[driver,*deps],sysroot=True)
        print('Compilando RADV para Haiku...',flush=True)
        radv.build(work/'cross',cache,fetch,sdk/'sysroot.tar',output)
        # Use the same private WSI declarations as the exact RADV build.
        shutil.copyfile(work/'cross/mesa/include/vulkan/vulkan_haiku.h',
                        work/'video/vulkan/vulkan_haiku.h')
        inputs.append(work/'radv')
        print('Compilando FFmpeg privado do Firefox...',flush=True)
        inputs.append(firefox_codec.build(work/'ffmpeg-build',cache,fetch,
                                         output/'ffmpeg-build.log',work/'cross/root'))
        firefox_codec.stage_surface(work/'ffmpeg-build', work/'video')
        print('Compilando FFVPX para o Firefox do Haiku...',flush=True)
        root = work/'cross/root'
        inputs.append(ffvpx.build(work/'mozilla',cache,fetch,output/'ffvpx-build.log',
                                   root/'boot/system/ffvpx',root))
        check_compositor.stage_swgl(work/'video',work/'mozilla'/'firefox-161.0')
        guest(work,output,builder,image,inputs)
        guest(work,output,None,image,[])
        media.save_media([image],probook.ROOT/'radeon-lab.json',output)
        print(output/'media')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    actions = parser.add_mutually_exclusive_group()
    actions.add_argument('--report', type=Path, help='Interpretar o relatório automático ProBook-Radeon')
    actions.add_argument('--check', action='store_true', help='Conferir fontes e simular o I²C sem montar a imagem')
    args = parser.parse_args()
    if args.report:
        try:
            print(*read_report(args.report.read_text()), sep='\n')
        except (ValueError, OSError) as error:
            parser.error(str(error))
    else:
        run(args.check)
