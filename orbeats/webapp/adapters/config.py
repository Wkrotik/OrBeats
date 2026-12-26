"""Read, write and build ps4_config.json."""

from __future__ import annotations

import json
from pathlib import Path

from . import paths

TITLE_ID = "CUSA12878"


def load_config() -> dict:
    """Read ps4_config.json; fall back to the shipped example's defaults."""
    if paths.CONFIG_PATH.exists():
        with open(paths.CONFIG_PATH, encoding="utf-8") as f:
            return json.load(f)
    if paths.EXAMPLE_CONFIG_PATH.exists():
        with open(paths.EXAMPLE_CONFIG_PATH, encoding="utf-8") as f:
            return json.load(f)
    return {}


def save_config(cfg: dict) -> Path:
    """Write ps4_config.json (gitignored — per-machine paths/credentials)."""
    with open(paths.CONFIG_PATH, "w", encoding="utf-8") as f:
        json.dump(cfg, f, indent=2)
        f.write("\n")
    return paths.CONFIG_PATH


def build_wizard_config(dump_root: str | Path, ps4_ip: str, ftp_port: int = 2121,
                        ftp_user: str = "anonymous", ftp_password: str = "",
                        extra: dict | None = None) -> dict:
    """
    Build a fully-localized ps4_config.json from wizard answers.

    Every path is derived from THIS release's location (release finding #1:
    the pipeline's built-in defaults are devcontainer-absolute). The dump may
    live anywhere — `game_dump_dir`/`dump_dir` point at the user's chosen
    folder verbatim.
    """
    root = Path(dump_root).expanduser()
    patch = root / f"{TITLE_ID}-patch"
    cfg = {
        "ps4": {"ip": ps4_ip, "ftp_port": int(ftp_port),
                "ftp_user": ftp_user, "ftp_password": ftp_password},
        "title": {"id": TITLE_ID, "name": "Beat Saber"},
        "paths": {
            "afr_base": "/data/GoldHEN/AFR",
            "afr_target_suffix": "_v3.bundle",
            "game_dump_dir": str(patch),
            "template_dir": "Media/StreamingAssets/BeatmapLevelsData",
            "output_dir": str(paths.DATA_DIR / "custom_songs"),
        },
        "pack_modes": {
            "packs": [],  # AUTO-DISCOVER (Exp 224): scope = packs with local builds
            "build_dir": str(paths.DATA_DIR / "pack_modes_bundles"),
            "song_ids_path": str(paths.SONG_CATALOG),
            "dump_dir": str(patch),
            "catalog_key": "aa/catalog.json",
            "patched_catalog": "catalog_pack_modes.json",
            "patched_catalog_local": str(paths.DATA_DIR / "catalog_pack_modes.json"),
        },
        "mass_deploy": {
            "bundle_dir": str(paths.DATA_DIR / "mass_bundles"),
            "slots": [],
        },
    }
    if extra:
        for section, values in extra.items():
            cfg.setdefault(section, {}).update(values)
    return cfg
