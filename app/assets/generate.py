"""generate.py <Archivo variable font>: draws the app's pictures from the project logo and cuts its fonts.

Needs rsvg-convert, Pillow and fontTools. The results are committed, so building the app needs none of them.
"""
import io
import re
import subprocess
import sys
from pathlib import Path

from PIL import Image

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
BACKGROUND = "#151517"
LOGO = "".join(re.findall(r"<path.*?/>", (ROOT / "icon.svg").read_text()))
WORD = "".join(re.findall(r"<path.*?/>", (HERE / "wordmark.svg").read_text(), re.S))
# The logo's cut runs through (178, 13) and (78, 243) of its 256 x 256 box, 30 degrees off vertical.
SLOPE = 0.57735


def png(svg, name, size):
    raw = subprocess.check_output(["rsvg-convert", "--width", str(size[0]), "--height", str(size[1])], input=svg.encode())
    image = Image.open(io.BytesIO(raw)).convert("RGB")  # The PS4 wants pictures without transparency.
    assert image.size == size
    image.save(HERE / name, optimize=True)


def scene(width, height, logo_size, logo_y, extra=""):
    """The saber's cut runs across the whole picture: red side left, blue side right."""
    cx, cy, scale = width / 2, logo_y, logo_size / 256
    at = lambda y: cx + (cy - y) * SLOPE
    gap = 15.5 * scale
    cut = lambda dx: f"{at(0) + dx:.1f} 0 L{at(height) + dx:.1f} {height}"
    return f"""<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {width} {height}"><defs>
<radialGradient id="r" gradientUnits="userSpaceOnUse" cx="{cx - logo_size * .32}" cy="{cy}" r="{height * .95}"><stop offset="0" stop-color="#4a1a22"/><stop offset=".55" stop-color="#24161a"/><stop offset="1" stop-color="{BACKGROUND}"/></radialGradient>
<radialGradient id="b" gradientUnits="userSpaceOnUse" cx="{cx + logo_size * .32}" cy="{cy}" r="{height * .95}"><stop offset="0" stop-color="#123258"/><stop offset=".55" stop-color="#151f2e"/><stop offset="1" stop-color="{BACKGROUND}"/></radialGradient></defs>
<rect width="{width}" height="{height}" fill="{BACKGROUND}"/>
<path fill="url(#r)" d="M0 0L{cut(-gap)}L0 {height}Z"/><path fill="url(#b)" d="M{width} 0L{cut(gap)}L{width} {height}Z"/>
<g transform="translate({cx - 128 * scale} {cy - 128 * scale}) scale({scale})">{LOGO}</g>{extra}</svg>"""


def main():
    wordmark = f'<svg x="672" y="776" width="576" height="95" viewBox="284 40 1067 176">{WORD}</svg>'
    png(scene(1920, 1080, 460, 440, wordmark), "splash.png", (1920, 1080))
    png(scene(1920, 1080, 460, 540), "background.png", (1920, 1080))
    png(scene(512, 512, 400, 256), "icon.png", (512, 512))
    header = f'<rect width="280" height="56" fill="{BACKGROUND}"/><svg width="56" height="56" viewBox="6 6 244 244">{LOGO}</svg>' \
             f'<svg x="72" y="11" width="206" height="34" viewBox="284 40 1067 176">{WORD}</svg>'
    png(f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 280 56">{header}</svg>', "header.png", (280, 56))

    from fontTools.ttLib import TTFont
    from fontTools.varLib.instancer import instantiateVariableFont
    for name, weight in (("medium", 500), ("bold", 700)):
        font = TTFont(sys.argv[1])
        instantiateVariableFont(font, {"wght": weight, "wdth": 100}, inplace=True)
        for table in ("GSUB", "GDEF", "STAT", "DSIG"):  # The app only uses outlines, widths and kerning.
            if table in font:
                del font[table]
        font.save(HERE / f"archivo-{name}.ttf")


if __name__ == "__main__":
    main()
