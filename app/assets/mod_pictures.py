"""How the pictures of our mods look. The mod repository draws them with this. Needs rsvg-convert."""
import subprocess

INK, BLUE, RED, DIM = "#F5F5F6", "#4A9DFF", "#FF5A6A", "#55555E"
LINE = f'fill="none" stroke-width="22" stroke-linecap="round" stroke-linejoin="round"'

def draw(shape, out):
    svg = f'<svg xmlns="http://www.w3.org/2000/svg" width="512" height="512"><defs><linearGradient id="b" x2="0" y2="1"><stop stop-color="#2D2D31"/><stop offset="1" stop-color="#1C1C1F"/></linearGradient></defs>' \
          f'<rect width="512" height="512" fill="url(#b)"/>{shape}</svg>'
    subprocess.run(["rsvg-convert", "-o", str(out)], input=svg.encode(), check=True)
