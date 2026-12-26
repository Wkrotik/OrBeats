"""Exp309 UI cleanup; no console/network and no claims about hardware proof."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def test_first_position_is_only_for_independent_ids_with_stock_proof_last():
    header = (ROOT / "include/additive_song_packs.h").read_text()
    assert "const bool custom_first = custom_level_id != NULL;" in header
    assert "const size_t stock_begin = custom_first ? 1 : 0;" in header
    assert "const size_t custom_index = custom_first ? 0 : old_count;" in header
    assert "dst + stock_begin + n, src[n]" in header
    assert "if (verify[stock_begin + n] != src[n])" in header
    assert "if (verify[custom_index] != pack)" in header
    # Pack identity/display name is not a punctuation-based sorting workaround.
    assert 'kPackName[] = "OrBeats"' in header
    assert 'kPackId[] = "bsd_additive_stock_proof_v1"' in header


def test_no_extra_ui_hook_or_stock_field_changes_for_pack_position():
    source = (ROOT / "src/main.cpp").read_text()
    assert '"SetupBeatmapLevelPacks"' not in source
    assert '"ShowPacksInSecondChildController"' not in source
    header = (ROOT / "include/additive_song_packs.h").read_text()
    assert "field_set_value(source," not in header
    assert "field_set_value(level," not in header
    assert "read_ref(a, model, mf[i]) != prepared[i]" in header


def test_boot_toast_has_credits_but_no_counter():
    source = (ROOT / "src/main.cpp").read_text()
    assert " features ON)" not in source
    assert "Wkrotik" in source
    assert "enabled_count" not in source
    assert (ROOT / "webapp/VERSION").read_text().strip() == "0.7.41"
