"""Draws ../icon.svg into include/orbeats_branding.h: the pack's cover and the picture of the start notification.

Needs rsvg-convert and Pillow. The result is committed, so building the plugin needs neither.
"""
import io
import subprocess
from pathlib import Path

from PIL import Image

HERE = Path(__file__).resolve().parent

raw = subprocess.check_output(["rsvg-convert", "--width", "512", "--height", "512", HERE.parent / "icon.svg"])
out = io.BytesIO()
Image.open(io.BytesIO(raw)).convert("RGBA").save(out, "PNG", optimize=True)
data = out.getvalue()
rows = "".join("    " + ",".join(f"0x{b:02x}" for b in data[i:i + 24]) + ",\n" for i in range(0, len(data), 24))
(HERE / "include/orbeats_branding.h").write_text(f"""// Drawn from icon.svg by generate_logo.py.
#pragma once
#include <stddef.h>
namespace OrBeatsBrand {{
static const unsigned char kLogoPng[]={{
{rows}}};
static const size_t kLogoBytes=sizeof(kLogoPng);
}}
""")
print(len(data), "bytes")
