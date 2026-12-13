"""Boot each generated image via USB and NVMe, without attaching real disks."""
import concurrent.futures
import json
import os
from pathlib import Path
import re
import socket
import subprocess
import tempfile
import time

if __package__:
    from . import media
else:
    import media


def check_artifacts(directory, lock):
    if json.loads((directory / 'release.json').read_text()) != lock:
        raise ValueError('As imagens pertencem a outra base. Recompile antes de testar.')
    expected = {'probook.img', 'probook-i2c.img', 'probook_tools', 'probook_i2c', 'probook_teclado'}
    for line in (directory / 'SHA256SUMS').read_text().splitlines():
        pair = re.fullmatch(r'([0-9a-f]{64})  (probook(?:-i2c)?\.img|probook_\w+-[\w.-]+\.hpkg)', line)
        if not pair:
            raise ValueError('Entrada inválida em SHA256SUMS')
        digest, name = pair.groups()
        key = name if name.endswith('.img') else name.split('-')[0]
        path = directory / name
        if key not in expected or path.is_symlink() or not path.is_file() or media.sha256(path) != digest:
            raise ValueError(f'Artefato inválido ou duplicado: {name}')
        expected.remove(key)
    if expected:
        raise ValueError('Faltam entradas em SHA256SUMS: ' + ', '.join(sorted(expected)))


def check_status(text, bus, experimental):
    lines = text.splitlines()
    variant = 'i2c' if experimental else 'base'
    if (not lines or lines[-1] != 'PROBOOK_SMOKE_OK'
            or not any(line.startswith(f'boot /dev/disk/{bus}/') for line in lines)
            or f'variant {variant}' not in lines
            or (experimental and 'keyboard Ação' not in lines)):
        raise RuntimeError(f'Teste incompleto para {variant} em {bus}: {text}')


def keyboard_test(work):
    """Use QEMU's emulated USB tablet to type Ação, including a correction."""
    with socket.socket(socket.AF_UNIX) as sock:
        sock.connect(str(work / 'qmp'))
        sock.settimeout(5)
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
            execute('screendump', filename='keyboard.ppm')
            with (work / 'keyboard.ppm').open('rb') as ppm:
                if ppm.readline().strip() != b'P6':
                    raise RuntimeError('Captura inesperada do QEMU')
                width, height = map(int, ppm.readline().split())
            w, h = min(1056, width - 17), min(354, (height - 1) * .42)
            # Shift, A, ç, ã, extra x, backspace, o and Enter.
            for col, row in [(0, 4), (0, 3), (9, 3), (3, 0), (2, 4), (10, 2), (8, 2), (10, 3)]:
                x = (width - 1 - w) / 2 + w * (col + .5) / 12
                y = height - 8 - h + h * (row + .5) / 6
                coords = {'x': x / (width - 1), 'y': y / (height - 1)}
                execute('input-send-event', events=[
                    {'type': 'abs', 'data': {'axis': axis, 'value': int(value * 32767)}}
                    for axis, value in coords.items()])
                time.sleep(.16)
                for pressed in (True, False):
                    execute('input-send-event', events=[
                        {'type': 'btn', 'data': {'button': 'left', 'down': pressed}}])
                    time.sleep(.13)


def boot(image, bus, cache, results):
    firmware, mcopy = media.tools(cache)
    experimental = image.stem.endswith('-i2c')
    label = f'{image.stem}-{bus}'
    print(f'Iniciando {label}...', flush=True)
    kvm = os.access('/dev/kvm', os.R_OK | os.W_OK)
    with tempfile.TemporaryDirectory(dir=cache) as tmp:
        work = Path(tmp)
        # Only this temporary FAT volume is writable across boots.
        exchange = work / 'exchange.img'
        with exchange.open('wb') as f:
            f.truncate(128 * 1024**2)
        subprocess.run(['mkfs.fat', '-F32', '-n', 'PROBOOK', exchange], check=True)
        subprocess.run([mcopy, '-i', exchange, Path(__file__).with_name('smoke.sh'), '::'], check=True)
        device = 'nvme,serial=PROBOOKTEST' if bus == 'nvme' else 'usb-storage'
        (work / 'os.img').symlink_to(image.resolve())
        cmd = ['qemu-system-x86_64', '-machine', 'q35', '-accel', 'kvm' if kvm else 'tcg',
               '-cpu', os.getenv('KVM_CPU', 'host') if kvm else 'max', '-m', '2048', '-smp', '2',
               '-nic', 'none', '-display', 'none', '-monitor', 'unix:monitor,server=on,wait=off',
               '-qmp', 'unix:qmp,server=on,wait=off',
               '-drive', f'if=pflash,format=raw,readonly=on,file={firmware}',
               '-drive', 'if=none,id=os,format=raw,snapshot=on,file=os.img',
               '-device', 'qemu-xhci', '-device', 'usb-tablet',
               '-device', f'{device},drive=os,bootindex=1',
               '-drive', 'format=raw,file=exchange.img']
        with subprocess.Popen(cmd, cwd=work) as vm:
            try:
                time.sleep(int(os.getenv('BOOT_WAIT', '16' if kvm else '100')))
                with socket.socket(socket.AF_UNIX) as monitor:
                    monitor.connect(str(work / 'monitor'))
                    monitor.settimeout(.01)
                    media.launch(monitor, 'smoke.sh', work, results, label)
                    if experimental:
                        time.sleep(3 if kvm else 9)
                        keyboard_test(work)
                    try:
                        vm.wait(timeout=60 if kvm else 180)
                    except subprocess.TimeoutExpired:
                        media.capture(monitor, work, results / f'{label}-timeout.ppm')
                        raise
            finally:
                if vm.poll() is None:
                    vm.kill()
        if vm.returncode:
            raise RuntimeError(f'QEMU falhou em {label}')
        for name in ('status', 'report'):
            subprocess.run([mcopy, '-oi', exchange, f'::{name}.txt', work / f'{name}.txt'], check=True)
        status = (work / 'status.txt').read_text()
        check_status(status, bus, experimental)
        (results / f'{label}.txt').write_text(status + (work / 'report.txt').read_text())
        print(f'{label} OK', flush=True)


def run(lock, cache, out):
    directory = out / 'media'
    cache.mkdir(exist_ok=True, parents=True)
    check_artifacts(directory, lock)
    results = out / 'checks'
    results.mkdir(exist_ok=True)
    with concurrent.futures.ThreadPoolExecutor(max_workers=2) as pool:
        tests = [pool.submit(boot, directory / name, bus, cache, results)
                 for name in ('probook-i2c.img', 'probook.img') for bus in ('usb', 'nvme')]
        for test in tests:
            test.result()
    check_artifacts(directory, lock)
    print('Quatro inicializações verificadas. Relatórios em', results)
