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
    from . import media, synthetic_audio, video_samples
else:
    import media, synthetic_audio, video_samples


def check_artifacts(directory, lock):
    if json.loads((directory / 'release.json').read_text()) != lock:
        raise ValueError('As imagens pertencem a outra base. Recompile antes de testar.')
    expected = {'probook.img', 'probook-i2c.img', 'probook_tools', 'probook_i2c', 'probook_gpu', 'probook_reader', 'probook_teclado'}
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
    vram = 32768 if bus == 'nvme' else 16384
    full = [line for line in lines if line.startswith('gpu_fullhd ')]
    if experimental:
        match = re.fullmatch(r'gpu_fullhd pages=4052 runs=([1-9][0-9]{0,3}) '
                             r'commands=2048 copy=8296448 submitted=0', full[0]) if len(full) == 1 else None
        tables = [line for line in lines if line.startswith('gpu_table ')]
        if tables != ['gpu_table contiguous=32768 identity_pages=4060 installed=0']:
            raise RuntimeError('Tabela de páginas ausente, duplicada ou inválida')
        if not match or int(match[1]) > 4060:
            raise RuntimeError('Resultado Full HD ausente, duplicado ou inválido')
    if (not lines or lines[-1] != 'PROBOOK_SMOKE_OK'
            or not any(line.startswith(f'boot /dev/disk/{bus}/') for line in lines)
            or f'variant {variant}' not in lines
            or 'abnt2 açãoé-=' not in lines
            or 'gl pixel OK' not in lines
            or (experimental and not {'gpu aperture OK', 'gpu staging OK', 'gpu fullhd OK', 'gpu render absent OK',
                                       'gpu firmware OK', f'gpu memory {vram} OK'} <= set(lines))
            or (experimental and bus == 'nvme' and not
                ({f'firefox normal {checks} OK'
                  for checks in ('wasm canvas vp8', 'webgl h264 vp9 av1', 'texture', 'motion')}
                 | {'firefox reader idle OK', 'firefox reader original OK', 'firefox reader saved OK'}) <= set(lines))
            or (experimental and 'keyboard Ação' not in lines)
            or (experimental and bus == 'usb' and not {'hda flat sent', 'panel history OK'} <= set(lines))):
        raise RuntimeError(f'Teste incompleto para {variant} em {bus}: {text}')


def keyboard_test(work):
    """Use QEMU's emulated USB tablet to type Ação, including a correction."""
    with media.tablet(work) as (execute, width, height):
        w, h = min(1056, width - 17), min(354, (height - 1) * .42)
        # Shift, A, ç, ã, extra x, backspace, o and Enter.
        for col, row in [(0, 4), (0, 3), (9, 3), (3, 0), (2, 4), (10, 2), (8, 2), (10, 3)]:
            x = (width - 1 - w) / 2 + w * (col + .5) / 12
            y = height - 8 - h + h * (row + .5) / 6
            media.tap(execute, x, y, width, height)


def reader_test(monitor, work, results, label, vm, minute=False):
    """Switch the article theme, restore automatic mode and exercise both actions."""
    with media.tablet(work) as (execute, width, height):
        for step, color in [('blog', '934627'), ('news', 'a02824')]:
            pixel = bytes.fromhex(color)
            dest = results / f'{label}-{step}.ppm'
            for _ in range(95):
                if vm.poll() is not None:
                    return
                data = media.capture(monitor, work, dest)
                pos = data.find(pixel*70)
                if pos >= 0 and pos % 3 == 0:
                    y, x = divmod(pos//3, width)
                    if step == 'news':
                        # Left neighbour of the primary action saves this site.
                        x -= 100
                    else:
                        x += 48
                    # The guest samples the stationary article before this click.
                    time.sleep(9 if step == 'blog' else .8)
                    if step == 'blog':
                        # The picker is the first focusable element. Check a real
                        # paint in each theme at the original button position.
                        media.key(monitor, 'tab')
                        for key, style, accent in [('end', 'text', '09665d'),
                                                   ('home', 'auto', color)]:
                            media.key(monitor, key)
                            shot = results / f'{label}-{style}.ppm'
                            for _ in range(10):
                                time.sleep(.35)
                                pixels = media.capture(monitor, work, shot)
                                row = (width*(y+5)+x-32)*3
                                if bytes.fromhex(accent)*32 in pixels[row:row+240]:
                                    break
                            else:
                                raise RuntimeError(f'Tema {style} não apareceu no Firefox')
                            print(label, 'tema', style, flush=True)
                    media.tap(execute,x,y+17,width,height)
                    # Leave the button so :hover cannot darken the next page.
                    execute('input-send-event', events=[
                        {'type': 'abs', 'data': {'axis': 'y', 'value': 15000}}])
                    print(label, step, 'clique', x, y+17, flush=True)
                    if step == 'blog':
                        # Avoid copying 4K screenshots during playback. The
                        # minute-long VP9 stream adds 55 s to this sequence.
                        time.sleep(80 if minute else 25)
                    break
                time.sleep(1)
            else:
                return


def panel_test(monitor, work, results, label):
    """Exercise Save and Reset through the real panel on the live USB desktop."""
    for _ in range(35):
        pixels = media.capture(monitor, work, results / f'{label}-panel.ppm')
        if pixels.count(bytes((27, 48, 65))) > 50000:
            break
        time.sleep(1)
    else:
        raise RuntimeError('Painel indisponível no teste USB.')
    with media.tablet(work) as (execute, width, height):
        # Positions relative to the centred window with the live system font.
        def press(x, y):
            media.tap(execute, width // 2 + x, height // 2 + y, width, height)

        def save():
            press(0, 247)
            time.sleep(1.5)

        save()
        for y in (-167, -101, -37):
            for x in (-303, 0, 303):
                press(x, y)
        save()
        press(-264, 56)
        press(0, -101)
        press(0, -101)
        save()
        press(-264, 56)
        # The separate USB VM has a silent virtual HDA. A recording of
        # silence should be counted as flat and never queued for playback.
        press(240, 166)
        time.sleep(6)
        save()


def boot(image, bus, cache, results):
    label = f'{image.stem}-{bus}'
    passed = results / f'{label}.txt'
    failed = results / f'{label}-failed.txt'
    if passed.exists():
        passed.replace(results / f'{label}-previous.txt')
    failed.unlink(missing_ok=True)
    try:
        _boot(image, bus, cache, results, failed)
    except Exception as error:
        with failed.open('a') as log:
            print(f'{type(error).__name__}: {error}', file=log)
        raise
    failed.unlink(missing_ok=True)


def _boot(image, bus, cache, results, failed):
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
        replay = experimental and bus == 'nvme'
        minute = replay and os.getenv('PROBOOK_MINUTE_VP9') == '1'
        if replay:
            video = work / 'probe.webm'
            subprocess.run(['ffmpeg', '-loglevel', 'error', '-f', 'lavfi', '-i',
                            'testsrc2=duration=1:size=160x90:rate=12', '-an', '-c:v', 'libvpx',
                            '-b:v', '70k', '-threads', '1', video], check=True)
            samples = video_samples.generate(work)
            if minute:
                long_clip = video_samples.minute_vp9(work/'vp9.webm')
                samples.append(long_clip.rename(work/'minute.webm'))
            subprocess.run([mcopy, '-i', exchange, video, *samples, Path(__file__).with_name('web.html'),
                            Path(__file__).with_name('webtest.py'), '::'], check=True)
        device = 'nvme,serial=PROBOOKTEST' if bus == 'nvme' else 'usb-storage'
        (work / 'os.img').symlink_to(image.resolve())
        cmd = ['qemu-system-x86_64', '-machine', 'q35', '-accel', 'kvm' if kvm else 'tcg',
               '-cpu', os.getenv('KVM_CPU', 'host') if kvm else 'max', '-m', '4096' if replay else '2048', '-smp', '2',
               '-nic', 'none', '-display', 'none', '-monitor', 'unix:monitor,server=on,wait=off',
               '-qmp', 'unix:qmp,server=on,wait=off',
               '-drive', f'if=pflash,format=raw,readonly=on,file={firmware}',
               '-drive', 'if=none,id=os,format=raw,snapshot=on,file=os.img',
               '-device', 'qemu-xhci', '-device', 'usb-tablet',
               '-device', f'{device},drive=os,bootindex=1',
               '-drive', 'format=raw,file=exchange.img']
        if replay:
            # Exercise a different DISPI memory size on the NVMe boot.
            cmd.extend(['-vga', 'none', '-device', 'VGA,vgamem_mb=32'])
        if experimental and bus == 'usb':
            # Silent virtual HDA with no access to the host audio system.
            cmd.extend(['-audiodev', 'none,id=silent', '-device', 'ich9-intel-hda',
                        '-device', 'hda-duplex,audiodev=silent'])
        env = synthetic_audio.configure(work, cmd) if replay else None
        with subprocess.Popen(cmd, cwd=work, env=env) as vm:
            try:
                time.sleep(int(os.getenv('BOOT_WAIT', '16' if kvm else '100')))
                with socket.socket(socket.AF_UNIX) as monitor:
                    monitor.connect(str(work / 'monitor'))
                    monitor.settimeout(.01)
                    media.launch(monitor, 'smoke.sh', work, results, label)
                    if experimental:
                        time.sleep(3 if kvm else 9)
                        if vm.poll() is None:
                            keyboard_test(work)
                    time.sleep(3 if kvm else 9)
                    # Physical key positions on the Brazilian ABNT2 layout.
                    for key in ('a', 'semicolon', 'apostrophe', 'a', 'o',
                                'bracket_left', 'e', 'minus', 'equal', 'ret'):
                        if vm.poll() is not None:
                            break
                        media.key(monitor, key)
                    if replay:
                        reader_test(monitor, work, results, label, vm, minute)
                    if experimental and bus == 'usb' and vm.poll() is None:
                        panel_test(monitor, work, results, label)
                    try:
                        vm.wait(timeout=245 if replay else (60 if kvm else 180))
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
        report = (work / 'report.txt').read_text()
        failed.write_text(status + report)
        check_status(status, bus, experimental)
        if minute and 'firefox continuous vp9 OK' not in status.splitlines():
            raise RuntimeError('Faltou a passagem de um minuto no Firefox')
        if replay:
            if 'audio_replay sent' not in status.splitlines():
                raise RuntimeError('O Haiku não confirmou o envio do trecho gravado.')
            summary = synthetic_audio.check(work / 'result.raw')
            print(summary, flush=True)
            status += summary + '\n'
        (results / f'{label}.txt').write_text(status + report)
        print(f'{label} OK', flush=True)


def run(lock, cache, out, browser_only=False):
    directory = out / 'media'
    cache.mkdir(exist_ok=True, parents=True)
    check_artifacts(directory, lock)
    results = out / ('browser-checks' if browser_only else 'checks')
    results.mkdir(exist_ok=True)
    if browser_only:
        boot(directory / 'probook-i2c.img', 'nvme', cache, results)
        check_artifacts(directory, lock)
        print('Navegador verificado em VM isolada. Relatório em', results)
        return
    with concurrent.futures.ThreadPoolExecutor(max_workers=2) as pool:
        tests = [pool.submit(boot, directory / name, bus, cache, results)
                 for name in ('probook-i2c.img', 'probook.img') for bus in ('usb', 'nvme')]
        for test in tests:
            test.result()
    check_artifacts(directory, lock)
    print('Quatro inicializações verificadas. Relatórios em', results)
