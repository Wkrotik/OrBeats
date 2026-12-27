#!/usr/bin/env python3
"""Draws the pictures of the built-in mods: `python3 assets/mod_pictures.py`. Needs rsvg-convert. The mod repository uses `draw` from here for its own."""
import subprocess, sys
from pathlib import Path

INK, BLUE, RED, DIM = "#F5F5F6", "#4A9DFF", "#FF5A6A", "#55555E"
LINE = f'fill="none" stroke-width="22" stroke-linecap="round" stroke-linejoin="round"'

SHAPES = {
    "songs": f'<path d="M190 344V170l150-32v174" {LINE} stroke="{INK}"/><circle cx="160" cy="346" r="36" fill="{BLUE}"/><circle cx="310" cy="314" r="36" fill="{BLUE}"/>',
    "models": f'<path d="M150 372l180-222" {LINE} stroke="{RED}"/><path d="M362 372L182 150" {LINE} stroke="{BLUE}"/><path d="M150 372l24-30M362 372l-24-30" stroke-width="44" fill="none" stroke-linecap="round" stroke="{INK}"/>',
    "page": f'<path d="M136 180h240M136 256h240M136 332h240" {LINE} stroke="{INK}"/><circle cx="302" cy="180" r="30" fill="{BLUE}"/><circle cx="196" cy="256" r="30" fill="{BLUE}"/><circle cx="272" cy="332" r="30" fill="{BLUE}"/>',
}


def draw(shape, out):
    svg = f'<svg xmlns="http://www.w3.org/2000/svg" width="512" height="512"><defs><linearGradient id="b" x2="0" y2="1"><stop stop-color="#2D2D31"/><stop offset="1" stop-color="#1C1C1F"/></linearGradient></defs>' \
          f'<rect width="512" height="512" fill="url(#b)"/>{shape}</svg>'
    subprocess.run(["rsvg-convert", "-o", str(out)], input=svg.encode(), check=True)


if __name__ == "__main__":
    for name, shape in SHAPES.items():
        draw(shape, Path(__file__).parent / f"mods/{name}.png")
