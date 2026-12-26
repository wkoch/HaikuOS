"""Generate short, local, silent streams of the same scene for the guest browser."""
from pathlib import Path
import subprocess


def generate(folder, include_hevc=False):
    specs = [
        ('h264.mp4', 'libx264', ['-preset', 'veryfast', '-movflags', '+faststart']),
        ('vp9.webm', 'libvpx-vp9', ['-deadline', 'realtime', '-cpu-used', '7', '-row-mt', '1']),
        ('av1.webm', 'libaom-av1', ['-usage', 'realtime', '-cpu-used', '8', '-row-mt', '1']),
    ]
    if include_hevc:
        specs.insert(1, ('hevc.mp4', 'libx265', ['-preset', 'veryfast', '-x265-params', 'log-level=error', '-movflags', '+faststart']))
    files = []
    for name, encoder, args in specs:
        path = Path(folder) / name
        subprocess.run(['ffmpeg', '-nostdin', '-loglevel', 'error', '-f', 'lavfi',
                        '-i', 'testsrc2=duration=5:size=1920x1080:rate=60', '-an', '-pix_fmt',
                        'yuv420p', '-c:v', encoder, *args, '-g', '60', '-b:v', '8M',
                        '-threads', '4', path], timeout=180, check=True)
        files.append(path)
    return files


def minute_vp9(clip):
    """One continuous minute from the five-second stream, with no seek or re-encode."""
    folder = clip.parent/'minute'
    folder.mkdir(exist_ok=True)
    video = folder/'vp9.webm'
    subprocess.run(['ffmpeg','-nostdin','-loglevel','error','-stream_loop','11','-i',clip,
                    '-an','-c','copy','-y',video], check=True, timeout=60)
    return video
