"""compare_media.py <folder of maps>...: covers and menu clips from the C++ code against Pillow and FFmpeg."""
import json, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor
from io import BytesIO
from pathlib import Path

import numpy as np
from PIL import Image, ImageOps

TOOL = Path(__file__).resolve().parents[1] / "build/host/orbtool"


def one(folder):
    names = {p.name.lower(): p for p in folder.iterdir()}
    info = json.loads(names["info.dat"].read_text("utf-8-sig"))
    song = info.get("_songFilename") or info["audio"]["songFilename"]
    cover = info.get("_coverImageFilename") or info.get("coverImageFilename")
    out = []
    with tempfile.TemporaryDirectory(prefix="orb-media-") as tmp:
        def run(*args):
            r = subprocess.run([TOOL, *map(str, args)], capture_output=True, text=True)
            if r.returncode or r.stderr:
                out.append(f"{folder.name} {args[0]}: {r.stderr[-300:].strip()}")
                return False
            return True
        if run("cover", names[cover.lower()], tmp + "/c.png"):
            a = np.asarray(Image.open(tmp + "/c.png").convert("RGB"), float)
            source = ImageOps.exif_transpose(Image.open(names[cover.lower()])).convert("RGB")
            b = np.asarray(ImageOps.fit(source, (512, 512), Image.Resampling.LANCZOS), float)
            error = np.abs(a - b).mean()
            if a.shape != (512, 512, 3) or error > 2.5:
                out.append(f"{folder.name} cover differs by {error:.2f}")
        length = float(subprocess.run(["ffprobe", "-v", "error", "-show_entries", "format=duration", "-of", "csv=p=0", names[song.lower()]], capture_output=True, text=True).stdout or 99)
        if length > 24 and run("preview", names[song.lower()], 12.5, 10, tmp + "/p.wav"):
            raw = Path(tmp + "/p.wav").read_bytes()
            a = np.frombuffer(raw[44:], "<i2").astype(float).reshape(-1, 2)
            decoded = subprocess.run(["ffmpeg", "-v", "error", "-i", names[song.lower()], "-map", "0:a:0", "-ac", "2", "-ar", "44100", "-f", "s16le", "-"], capture_output=True).stdout
            whole = np.frombuffer(decoded, "<i2").astype(float).reshape(-1, 2)
            b = whole[551250:551250 + 441000]
            # Files with odd time labels may start a few milliseconds apart, and mono is mixed at another volume.
            size = 1 << 20
            match = np.fft.irfft(np.fft.rfft(a[:, 0], size) * np.conj(np.fft.rfft(b[2205:-2205, 0], size)))
            shift = int(np.argmax(match))
            x, y = a[shift:shift + len(b) - 4410].ravel(), b[2205:-2205].ravel()
            likeness = (x * y).sum() / np.sqrt((x * x).sum() * (y * y).sum()) if len(x) == len(y) else 0
            if len(a) != len(b) or abs(shift - 2205) > 441 or likeness < 0.99:
                out.append(f"{folder.name} preview: {len(a)} / {len(b)} samples, {shift - 2205} apart, likeness {likeness:.4f}")
    return out


folders = [p for root in sys.argv[1:] for p in sorted(Path(root).iterdir()) if p.is_dir()]
with ThreadPoolExecutor(8) as pool:
    problems = [line for lines in pool.map(one, folders) for line in lines]
print("\n".join(problems))
print(len(folders), "maps,", len(problems), "problems")
sys.exit(bool(problems))
