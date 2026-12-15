"""File-only QEMU audio path. No real microphone or speaker device is configured."""
from array import array
import math
import os
import struct

RATE = 48000
HZ = 730


def configure(work, cmd):
    # A distinct test frequency, unrelated to ProBook's output test tones.
    second = b''.join(struct.pack('<hh', *([int(4000 * math.sin(math.tau * HZ * i / RATE))] * 2))
                      for i in range(RATE))
    with (work / 'source.raw').open('wb') as out:
        for _ in range(120):
            out.write(second)
    config = work / 'virtual.conf'
    config.write_text('''pcm.discard { type null }
pcm.inject {
    type file
    slave.pcm "discard"
    file "/dev/null"
    infile "source.raw"
    format "raw"
}
pcm.collect {
    type file
    slave.pcm "discard"
    file "result.raw"
    format "raw"
}
''')
    cmd.extend(['-audiodev', 'alsa,id=synthetic,in.dev=inject,out.dev=collect,'
                'in.frequency=48000,out.frequency=48000,in.channels=2,out.channels=2,'
                'in.format=s16,out.format=s16', '-device', 'ich9-intel-hda',
                '-device', 'hda-duplex,audiodev=synthetic'])
    return dict(os.environ, ALSA_CONFIG_PATH=str(config))


def check(path):
    # Count positive-going zero crossings in non-silent 100 ms windows.
    matching = 0
    with path.open('rb') as stream:
        while len(data := stream.read(RATE // 10 * 4)) == RATE // 10 * 4:
            if not data.strip(bytes(1)):
                continue
            samples = array('h', data)[::2]
            if max(samples) - min(samples) < 100:
                continue
            crossings = sum(a <= 0 < b for a, b in zip(samples, samples[1:]))
            if abs(crossings * 10 - HZ) <= 20:
                matching += 1
    if matching < 10:
        raise RuntimeError(f'Reprodução de {HZ} Hz insuficiente em QEMU ({matching} janelas).')
    return f'Áudio sintético de {HZ} Hz verificado em {matching} janelas de 100 ms'
