"""Compile the prepared Haiku I2C transaction against the host register model."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def check(kit):
    with tempfile.TemporaryDirectory() as tmp:
        tmp = Path(tmp)
        source = (kit / 'pch/pch_i2c.cpp').read_text()
        start = source.index('static status_t\nexec_command(')
        end = source.index('\n}', start) + 2
        (tmp / 'exec_command.inc').write_text(source[start:end])
        header = (kit / 'sim/i2c.h').read_text()
        ops = header[header.index('typedef uint16 i2c_addr;'):header.index('// bus/device handle')]
        (tmp / 'operations.inc').write_text(ops)
        subprocess.run(['g++', '-std=c++17', '-Wall', '-Werror', '-I', tmp, '-I', kit,
                        '-I', kit / 'pch', ROOT / 'tests/pch_sim.cpp', '-o', tmp / 'pch'], check=True)
        subprocess.run([tmp / 'pch'], timeout=10, check=True)


if __name__ == '__main__':
    check(ROOT / 'out/kit')
