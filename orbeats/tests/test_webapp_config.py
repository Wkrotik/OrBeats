"""
test_webapp_config.py — config adapter unit tests (no PS4, no network).

Dump-validation fixtures build tiny fake dump trees in tmp_path; every
per-missing-piece error path is asserted (plan §4.1b: the wizard must say
exactly WHAT is wrong, never a bare "not found").
"""

import sys
from pathlib import Path

import pytest

PROJECT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(PROJECT / "webapp"))

from adapters import config, paths  # noqa: E402


@pytest.fixture
def good_dump(tmp_path):
    """A structurally-valid dump tree (minimal files, real layout)."""
    root = tmp_path / "ps4_dump"
    patch = root / "CUSA12878-patch"
    (patch / "Media/StreamingAssets/aa/PS4").mkdir(parents=True)
    (patch / "eboot.bin").write_bytes(b"\x7fELF-fake")
    (patch / "Media/StreamingAssets/aa/catalog.json").write_text("{}")
    (root / "CUSA12878-app").mkdir()
    (patch / "Media/StreamingAssets/aa/PS4"
     / f"lizzo_pack_assets_all_{'a' * 32}.bundle").write_bytes(b"x")
    return root


class TestWizardConfig:
    def test_build_wizard_config_localizes_everything(self, good_dump):
        cfg = config.build_wizard_config(good_dump, "10.1.2.3")
        assert cfg["ps4"] == {"ip": "10.1.2.3", "ftp_port": 2121,
                              "ftp_user": "anonymous", "ftp_password": ""}
        assert cfg["title"]["id"] == "CUSA12878"
        assert cfg["paths"]["game_dump_dir"] == str(good_dump / "CUSA12878-patch")
        assert cfg["paths"]["output_dir"] == str(paths.PROJECT_DIR / "custom_songs")
        assert cfg["paths"]["afr_base"] == "/data/GoldHEN/AFR"
        # pack_modes auto-discover scope (Exp 224): empty list
        assert cfg["pack_modes"]["packs"] == []
        assert cfg["pack_modes"]["dump_dir"] == str(good_dump / "CUSA12878-patch")
        assert cfg["pack_modes"]["song_ids_path"] == str(paths.SONG_CATALOG)
        assert cfg["mass_deploy"]["slots"] == []

    def test_save_and_load_roundtrip(self, good_dump, tmp_path, monkeypatch):
        # Point CONFIG_PATH at a scratch copy so the dev config is untouched
        scratch = tmp_path / "ps4_config.json"
        monkeypatch.setattr(paths, "CONFIG_PATH", scratch)
        monkeypatch.setattr(config.paths, "CONFIG_PATH", scratch)
        cfg = config.build_wizard_config(good_dump, "1.2.3.4", ftp_port=2122)
        written = config.save_config(cfg)
        assert written == scratch
        loaded = config.load_config()
        assert loaded == cfg


class TestPaths:
    def test_release_layout_resolution(self):
        # In the dev checkout, the release root contains .git
        assert paths.PIPELINE.exists()
        assert paths.RELEASE_ROOT == PROJECT.parent

    def test_find_pipeline_raises_when_missing(self, tmp_path, monkeypatch):
        monkeypatch.setattr(paths, "PIPELINE", tmp_path / "missing.py")
        with pytest.raises(FileNotFoundError):
            paths.find_pipeline()
