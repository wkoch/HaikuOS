"""Create two USB images using the official Haiku toolchain in a disposable VM."""
from contextlib import contextmanager
import json
import os
from pathlib import Path
import shutil
import socket
import subprocess
import tempfile
import time

if __package__:
    from .probook import sha256
else:
    from probook import sha256


def key(monitor, name):
    monitor.sendall(f'sendkey {name} 40\n'.encode())
    time.sleep(.09)
    try:
        while monitor.recv(8192):
            pass
    except TimeoutError:
        pass


def capture(monitor, work, dest):
    """Store a guest-only screenshot, even when the VM exits on a timeout."""
    target = work / 'capture.ppm'
    target.unlink(missing_ok=True)
    monitor.sendall(b'screendump capture.ppm\n')
    for _ in range(50):
        time.sleep(.08)
        if not target.is_file():
            continue
        with target.open('rb') as f:
            try:
                magic = f.readline().strip()
                width, height = map(int, f.readline().split())
                f.readline()
            except ValueError:
                continue
            if magic == b'P6' and target.stat().st_size >= f.tell() + width * height * 3:
                shutil.copyfile(target, dest)
                return f.read()
    raise RuntimeError('Sem captura do monitor do QEMU.')


@contextmanager
def tablet(work):
    with socket.socket(socket.AF_UNIX) as sock:
        sock.settimeout(5)
        sock.connect(str(work / 'qmp'))
        with sock.makefile('rb') as stream:
            def execute(command, **args):
                request = {'execute': command, 'arguments': args}
                sock.sendall(json.dumps(request).encode() + b'\n')
                while True:
                    reply = json.loads(stream.readline())
                    if 'error' in reply:
                        raise RuntimeError(reply['error'])
                    if 'return' in reply:
                        return

            stream.readline()
            execute('qmp_capabilities')
            execute('screendump', filename='tablet.ppm')
            with (work / 'tablet.ppm').open('rb') as ppm:
                if ppm.readline().strip() != b'P6':
                    raise RuntimeError('Captura inesperada do QEMU')
                width, height = map(int, ppm.readline().split())
            yield execute, width, height


def tap(execute, x, y, width, height):
    coords = {'x': x / (width - 1), 'y': y / (height - 1)}
    execute('input-send-event', events=[
        {'type': 'abs', 'data': {'axis': axis, 'value': int(value * 32767)}}
        for axis, value in coords.items()])
    time.sleep(.16)
    for pressed in (True, False):
        execute('input-send-event', events=[
            {'type': 'btn', 'data': {'button': 'left', 'down': pressed}}])
        time.sleep(.13)


def desktop_state(pixels):
    # The default live desktop and FirstBootPrompt share a blue background.
    blue = pixels.count(bytes((51, 102, 152))) * 3
    if blue < len(pixels) // 5:
        return 'booting'
    if pixels.count(b'\xd8\xd8\xd8') > 50000 and pixels.count(b'\xff\xff\xff') > 10000:
        return 'welcome'
    # Nightlies have only three desktop icons. Require Deskbar grey
    # alongside the smaller white highlight in that case.
    white = pixels.count(b'\xff\xff\xff')
    if blue > len(pixels) * .85 and (white > 100 or
            (white >= 50 and pixels.count(b'\xd8\xd8\xd8') >= 500)):
        return 'desktop'
    return 'booting'


def launch(monitor, script, work, out, label):
    # FirstBootPrompt sometimes ignores Enter while input_server starts.
    # Retry only while the full prompt is still visible.
    # USB boot can stay on the logo longer while another VM decodes video.
    deadline = time.monotonic() + 90
    while time.monotonic() < deadline:
        pixels = capture(monitor, work, out / f'{label}-boot.ppm')
        state = desktop_state(pixels)
        if state == 'desktop':
            break
        if state == 'welcome':
            print(label, 'tela de boas-vindas', flush=True)
            time.sleep(1)
            key(monitor, 'ret')
            time.sleep(3)
        time.sleep(1)
    else:
        raise RuntimeError(f'Área de trabalho ausente em {label}.')
    print(label, 'área de trabalho', flush=True)
    time.sleep(2)
    codes = {' ': 'spc', '.': 'dot', '/': 'slash', '-': 'minus', ';': 'semicolon'}
    # Select the volume at the top left with the absolute USB pointer.
    # Type-ahead on the desktop can select the User Guide on a live boot.
    with tablet(work) as (execute, width, height):
        tap(execute, 52, 52, width, height)
    key(monitor, 'ret')
    time.sleep(1.5)
    for line in ['system', 'apps', 'terminal',
                 'mountvolume probook; bash /probook/' + script]:
        if line.startswith('mountvolume'):
            capture(monitor, work, out / f'{label}-terminal.ppm')
        for c in line:
            key(monitor, codes.get(c, c))
        key(monitor, 'ret')
        time.sleep(1.5)
    print(label, 'comando enviado', flush=True)


def tools(cache):
    firmware = Path(os.getenv('OVMF_CODE', '/usr/share/OVMF/OVMF_CODE_4M.fd'))
    if not firmware.is_file():
        raise RuntimeError('Defina OVMF_CODE com o caminho do firmware UEFI OVMF.')
    mcopy = shutil.which('mcopy') or str(cache / 'bin/mcopy')
    for name in ['qemu-system-x86_64', mcopy, 'mkfs.fat']:
        if not shutil.which(name):
            raise RuntimeError('Ferramenta ausente: ' + name)
    return firmware.resolve(), mcopy


def save_media(artifacts, manifest, out):
    # Assemble everything on the destination filesystem before replacing a build.
    # Leave the previous set intact, including files added by the user.
    dest = out / 'media'
    sums = ''.join(f'{sha256(path)}  {path.name}\n' for path in artifacts)
    with tempfile.TemporaryDirectory(dir=out) as tmp:
        ready = Path(tmp) / 'media'
        ready.mkdir()
        for path in artifacts:
            shutil.move(path, ready / path.name)
        (ready / 'SHA256SUMS').write_text(sums)
        shutil.copyfile(manifest, ready / 'release.json')
        if not dest.exists():
            ready.rename(dest)
            return
        previous = Path(tempfile.mkdtemp(prefix='previous-', dir=out)) / 'media'
        dest.rename(previous)
        try:
            ready.rename(dest)
        except OSError:
            previous.rename(dest)
            raise
        print('Mídia anterior preservada em', previous)


def check_builder(log):
    """Require the in-guest DMA result before replacing the last working media."""
    records = [line for line in log.splitlines() if line.startswith('edu ')]
    if log.rstrip().splitlines()[-1:] != ['PROBOOK_OK']:
        raise RuntimeError(log[-1800:])
    if records != ['edu dma table=32768 bytes=4096 partial=64 transfers=20 pixels=ok']:
        raise RuntimeError('Resultado DMA do QEMU EDU ausente, duplicado ou incompleto')
    if 'probook_edu' in log:
        raise RuntimeError('Driver exclusivo da VM encontrado na listagem de pacotes')


def build(base, kit, cache, out):
    firmware, mcopy = tools(cache)
    edu = subprocess.run(['qemu-system-x86_64', '-device', 'edu,help'],
                         stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if edu.returncode or 'dma_mask' not in edu.stdout:
        raise RuntimeError('Instale QEMU x86_64 com suporte ao dispositivo PCI EDU e dma_mask.')
    # QEMU only sees four newly created regular files, never host disks.
    with tempfile.TemporaryDirectory(dir=cache) as tmp:
        work = Path(tmp)
        disk = work / 'kit.img'
        with disk.open('wb') as stream:
            stream.truncate(384 * 1024**2)
        subprocess.run(['mkfs.fat', '-F32', '-n', 'PROBOOK', disk], check=True)
        subprocess.run([mcopy, '-si', disk, *kit.iterdir(),
                        Path(__file__).with_name('guest.sh'), '::'], check=True)
        variants = [work / 'probook.img', work / 'probook-i2c.img']
        disks = [work / 'builder.img', disk, *variants]
        for path in [disks[0], *variants]:
            shutil.copyfile(base, path)
        kvm = os.access('/dev/kvm', os.R_OK | os.W_OK)
        cmd = ['qemu-system-x86_64', '-machine', 'q35', '-accel', 'kvm' if kvm else 'tcg',
               '-cpu', os.getenv('KVM_CPU', 'host') if kvm else 'max', '-m', '3072', '-smp', '2',
               '-nic', 'none', '-display', 'none', '-monitor', 'unix:monitor,server=on,wait=off',
               '-qmp', 'unix:qmp,server=on,wait=off',
               '-device', 'edu,dma_mask=0xffffffff',
               '-device', 'qemu-xhci', '-device', 'usb-tablet',
               '-drive', f'if=pflash,format=raw,readonly=on,file={firmware.resolve()}']
        for path in disks:
            cmd.extend(['-drive', f'format=raw,file={path.name}'])
        print('Compilando no Haiku em QEMU...', flush=True)
        with subprocess.Popen(cmd, cwd=work) as vm:
            try:
                time.sleep(int(os.getenv('BOOT_WAIT', '16' if kvm else '100')))
                with socket.socket(socket.AF_UNIX) as mon:
                    mon.connect(str(work / 'monitor'))
                    mon.settimeout(.01)
                    launch(mon, 'guest.sh --disposable-vm bootstrap', work, out, 'builder')
                    try:
                        vm.wait(timeout=75 if kvm else 600)
                    except subprocess.TimeoutExpired:
                        mon.sendall(b'screendump timeout.ppm\n')
                        time.sleep(1)
                        shutil.copyfile(work / 'timeout.ppm', out / 'timeout.ppm')
                        raise RuntimeError('Confira out/timeout.ppm e ajuste BOOT_WAIT.')
            finally:
                if vm.poll() is None:
                    vm.kill()
        log = out / 'build.log'
        # Extract to a fresh file. Some mcopy versions still prompt for
        # confirmation on a terminal even with -o and an existing log.
        subprocess.run([mcopy, '-i', disk, '::build.log', work/'build.log'], check=True)
        shutil.copyfile(work/'build.log', log)
        if vm.returncode:
            raise RuntimeError(log.read_text()[-1800:])
        check_builder(log.read_text())
        print('QEMU EDU confirmou a tabela e os pixels em 20 transferências DMA.', flush=True)
        subprocess.run([mcopy, '-oi', disk, '::*.hpkg', work], check=True)
        packages = sorted(work.glob('*.hpkg'))
        if {path.name.split('-')[0] for path in packages} != {
                'probook_tools', 'probook_i2c', 'probook_gpu', 'probook_reader', 'probook_teclado'} or len(packages) != 5:
            raise RuntimeError('Faltam pacotes na imagem de compilação')
        save_media(variants + packages, kit / 'release.json', out)
        print(out / 'media')
