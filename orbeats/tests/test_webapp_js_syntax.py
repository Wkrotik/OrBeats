"""companion.js must parse, and every element it looks up must exist in companion.html."""

import re
from pathlib import Path

import pytest

quickjs = pytest.importorskip("quickjs", reason="quickjs not installed")

STATIC = Path(__file__).resolve().parents[1] / "webapp" / "static"


def test_companion_js_parses():
    source = (STATIC / "companion.js").read_text(encoding="utf-8")
    # new Function(body) parses without running anything, so no page is needed.
    quickjs.Context().eval(f"new Function({source!r})")


def test_looked_up_elements_exist():
    js = (STATIC / "companion.js").read_text(encoding="utf-8")
    html = (STATIC / "companion.html").read_text(encoding="utf-8")
    used = set(re.findall(r"""\$\(["']#?([A-Za-z0-9_-]+)["']\)""", js))
    defined = set(re.findall(r"""\bid=\\?["']([A-Za-z0-9_-]+)""", html + js))
    assert used
    assert not sorted(used - defined)
