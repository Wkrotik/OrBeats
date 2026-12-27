#!/usr/bin/env python3
"""Draws the pictures of the built-in mods: `python3 assets/mod_pictures.py`. Needs rsvg-convert. The mod repository uses `draw` from here for its own."""
import subprocess, sys
from pathlib import Path

INK, BLUE, RED, DIM = "#F5F5F6", "#4A9DFF", "#FF5A6A", "#55555E"
LINE = f'fill="none" stroke-width="22" stroke-linecap="round" stroke-linejoin="round"'

SHAPES = {
    "songs": f'<path d="M190 344V170l150-32v174" {LINE} stroke="{INK}"/><circle cx="160" cy="346" r="36" fill="{BLUE}"/><circle cx="310" cy="314" r="36" fill="{BLUE}"/>',
    "scoresaber": f'<path d="M168 150h176v70a88 88 0 0 1-176 0zM256 310v52M190 372h132" {LINE} stroke="{INK}"/><path d="M168 172h-42c0 52 18 76 50 82M344 172h42c0 52-18 76-50 82" {LINE} stroke="{BLUE}"/>',
    "models": f'<path d="M150 372l180-222" {LINE} stroke="{RED}"/><path d="M362 372L182 150" {LINE} stroke="{BLUE}"/><path d="M150 372l24-30M362 372l-24-30" stroke-width="44" fill="none" stroke-linecap="round" stroke="{INK}"/>',
    "replays": f'<path d="M166 196a112 112 0 1 1-22 80" {LINE} stroke="{INK}"/><path d="M160 128v74h74" {LINE} stroke="{INK}"/><path d="M232 210l78 48-78 48z" fill="{BLUE}"/>',
    "camera": f'<rect x="126" y="174" width="190" height="164" rx="26" {LINE} stroke="{INK}"/><path d="M316 238l72-44v124l-72-44z" fill="{BLUE}"/><circle cx="221" cy="256" r="30" fill="{BLUE}"/>',
    "maps": f'<rect x="140" y="140" width="96" height="96" rx="18" fill="{RED}"/><rect x="276" y="276" width="96" height="96" rx="18" fill="{BLUE}" transform="rotate(24 324 324)"/>'
            f'<path d="M290 188h82M331 147v82M147 324h82" {LINE} stroke="{INK}"/>',
    "menus": f'<rect x="126" y="150" width="260" height="212" rx="26" {LINE} stroke="{INK}"/><path d="M178 216h156M178 264h156" {LINE} stroke="{DIM}"/><path d="M178 312h80" {LINE} stroke="{BLUE}"/>',
    "page": f'<path d="M136 180h240M136 256h240M136 332h240" {LINE} stroke="{INK}"/><circle cx="302" cy="180" r="30" fill="{BLUE}"/><circle cx="196" cy="256" r="30" fill="{BLUE}"/><circle cx="272" cy="332" r="30" fill="{BLUE}"/>',
}


def draw(shape, out):
    svg = f'<svg xmlns="http://www.w3.org/2000/svg" width="512" height="512"><defs><linearGradient id="b" x2="0" y2="1"><stop stop-color="#2D2D31"/><stop offset="1" stop-color="#1C1C1F"/></linearGradient></defs>' \
          f'<rect width="512" height="512" fill="url(#b)"/>{shape}</svg>'
    subprocess.run(["rsvg-convert", "-o", str(out)], input=svg.encode(), check=True)


if __name__ == "__main__":
    for name, shape in SHAPES.items():
        draw(shape, Path(__file__).parent / f"mods/{name}.png")
