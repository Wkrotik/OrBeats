"""
paths.py — single source of location truth for the web app.

The web app is a THIN LAYER over the pipeline (plan §9.4 invariant 1): it must
spawn `tools/full_custom_song_pipeline.py` with CWD = the release/checkout root
(the pipeline derives PROJECT_ROOT from its own __file__, and its default config
paths are devcontainer-absolute — release finding #1). These helpers resolve
everything relative to THIS file so the webapp works from an extracted release
zip or a dev checkout unchanged.

LAYOUTS (Exp 270a): there are TWO real-world shapes, and they differ by one
level —
  dev checkout:  <root>/orbeats/webapp/   → PROJECT_DIR=orbeats,
                 RELEASE_ROOT=<root>; docs/, .agent/, ps4_dump/ live under <root>.
  release zip:   <extract>/webapp/  (flat — no orbeats/ wrapper)
                 → PROJECT_DIR=<extract> (the zip root), RELEASE_ROOT=<extract>'s
                 PARENT; docs/, requirements.txt live under <extract>.
Every RELEASE_ROOT-relative surface must therefore probe BOTH levels and use
whichever exists.
"""

from __future__ import annotations

import os
from pathlib import Path

# webapp/adapters/paths.py -> webapp -> orbeats -> release root
WEBAPP_DIR = Path(__file__).resolve().parent.parent
PROJECT_DIR = WEBAPP_DIR.parent          # .../orbeats  (or the zip root when flat)
RELEASE_ROOT = PROJECT_DIR.parent        # the release/checkout root (or the extract dir's parent when flat)

PIPELINE = PROJECT_DIR / "tools" / "full_custom_song_pipeline.py"
# Desktop code/static resources are versioned; user state survives code upgrades.
DATA_DIR = Path(os.environ.get("ORBEATS_STATE_DIR", str(PROJECT_DIR))).resolve()
WEBAPP_DATA_DIR = DATA_DIR / "webapp" if "ORBEATS_STATE_DIR" in os.environ else WEBAPP_DIR
CONFIG_PATH = DATA_DIR / "ps4_config.json"
EXAMPLE_CONFIG_PATH = PROJECT_DIR / "ps4_config.example.json"
SONG_CATALOG = PROJECT_DIR / "beat_saber_song_ids.json"


def release_root_surname() -> Path:
    """The level that actually holds release-root content (docs/, ps4_dump/).

    In the dev checkout that's RELEASE_ROOT (…/<root>/orbeats/…);
    in the flat release zip it's PROJECT_DIR (the zip root itself). Probes
    for the marker dirs both ways; falls back to RELEASE_ROOT (dev shape)."""
    for cand in (RELEASE_ROOT, PROJECT_DIR):
        if (cand / "docs").exists() or (cand / "ps4_dump").exists():
            return cand
    return RELEASE_ROOT


def find_pipeline() -> Path:
    """Locate the pipeline script; raise with a useful message if absent."""
    if PIPELINE.exists():
        return PIPELINE
    raise FileNotFoundError(
        f"Pipeline not found at {PIPELINE}. The web app must run from a "
        "release/checkout containing orbeats/tools/."
    )
