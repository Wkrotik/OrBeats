"""Real-world false refusals, reproduced with synthetic charts: no game inputs, network or console."""

import json
import shutil
import subprocess
import sys
from pathlib import Path

import additive_companion as core
import additive_convert
import additive_metadata as metadata
import additive_modes
import additive_v3_native as v3native
import additive_v4_native as v4native
import companion_api
import import_v2_additive as v2
import import_v3_additive as v3
import import_v4_additive as v4
import prepare_additive_bundle as prepare
import pytest
from test_additive_v4_import import audio, chart, source

ROOT = Path(__file__).resolve().parents[1]
needs_ffmpeg = pytest.mark.skipif(not shutil.which("ffmpeg"), reason="ffmpeg required")

# Shapes observed on published vanilla BeatSaver maps; the values here are invented.
EDITOR_BLOCK = {
    "editor": "beatmapper",
    "editorSettings": {"enabledFastWalls": False, "modSettings": {
        "customColors": {"isEnabled": True, "colorLeft": "#112233"}, "mappingExtensions": {"isEnabled": False}}},
    "songMetadata": {"title": "Fixture"},
    "description": "Mapped for a test",
    "automapper": "Fixture/2.0.0",
    "beatSage": {"id": "0", "events": ["DotBlocks"]},
    "characteristicData": [{"characteristic": "Standard", "label": "Fixture", "iconPath": "icon.png"}],
}


@pytest.fixture
def song(tmp_path):
    folder = tmp_path / "source"
    prepare.generate_probe(folder)
    return folder


def edit(path, change):
    data = json.loads(path.read_text())
    change(data)
    path.write_text(json.dumps(data))


def snapshot(folder):
    return {p.name: p.read_bytes() for p in folder.iterdir()}


@pytest.mark.parametrize("prefix", ["", "_"])
@pytest.mark.parametrize("key", EDITOR_BLOCK)
def test_descriptive_editor_fields_are_accepted_in_either_spelling(prefix, key):
    metadata.check({prefix + key: EDITOR_BLOCK[key]}, metadata.INFO_FIELDS)
    with pytest.raises(ValueError, match="custom metadata: " + prefix + key):
        metadata.check({prefix + key: EDITOR_BLOCK[key]})  # Only where an importer names it.


@pytest.mark.parametrize("key,value", [
    ("_editor", {"name": "x"}), ("_editor", "x" * 10001), ("_editors", []), ("_songMetadata", "x"),
    ("_editorSettings", []), ("_editorSettings", {"modSettings": []}), ("_information", "text"),
    ("_information", [{"mod": "x"}]), ("_warnings", [1]), ("characteristicData", [{"characteristic": 1}]),
    ("characteristicData", [{"characteristic": "Standard", "mod": "x"}]),
])
def test_malformed_descriptive_fields_still_refuse(key, value):
    with pytest.raises(ValueError, match="metadata|message list"):
        metadata.check({key: value}, metadata.INFO_FIELDS)


@pytest.mark.parametrize("settings", [
    {"modSettings": {"mappingExtensions": {"isEnabled": True}}},
    {"beatmapper": {"modSettings": {"mappingExtensions": {"isEnabled": True}}}},
    {"modSettings": {"futureMod": True}},
])
def test_enabled_editor_mods_are_dependencies_not_provenance(settings):
    with pytest.raises(ValueError, match="mod-dependent maps are not supported.*(mappingExtensions|futureMod)"):
        metadata.check({"_editorSettings": settings}, metadata.INFO_FIELDS)


@pytest.mark.parametrize("key", ["requirements", "_requirements", "suggestions", "_suggestions"])
def test_display_messages_are_allowed_but_dependencies_never_are(key):
    metadata.check({"_information": ["Made by a tool"], "warnings": ["Fast"], key: []})
    with pytest.raises(ValueError, match="mod-dependent maps are not supported .Chroma."):
        metadata.check({"_information": ["Made by a tool"], key: ["Chroma"]}, metadata.INFO_FIELDS)


@needs_ffmpeg
def test_v2_editor_metadata_imports_without_changing_any_chart(song, tmp_path):
    plain = tmp_path / "plain"
    v3.import_song(song, plain)
    expected = prepare.load_song(plain)

    def annotate(info):
        info["_customData"] = {"_" + k: v for k, v in EDITOR_BLOCK.items()}
        for d in info["_difficultyBeatmapSets"][0]["_difficultyBeatmaps"]:
            d["_customData"] = {"_requirements": [], "_information": ["Made by a tool"]}

    edit(song / "Info.dat", annotate)
    before = snapshot(song)
    result = additive_convert.convert(song, tmp_path)
    actual = prepare.load_song(result.folder)
    assert actual["maps"] == expected["maps"] and actual["pcm"] == expected["pcm"]
    assert snapshot(song) == before


@needs_ffmpeg
def test_v4_shares_the_same_metadata_policy_at_info_and_difficulty_level(tmp_path):
    root, _ = source(tmp_path)
    edit(root / "Info.dat", lambda info: info.update(customData=dict(EDITOR_BLOCK, editors={})))
    edit(root / "Info.dat", lambda info: info["difficultyBeatmaps"][0].update(
        customData={"difficultyLabel": "Fixture", "requirements": [], "information": ["Made by a tool"]}))
    assert additive_convert.convert(root, tmp_path).report["note_counts"] == {"ExpertPlus": 2}
    edit(root / "Info.dat", lambda info: info["difficultyBeatmaps"][0]["customData"].update(requirements=["Chroma"]))
    with pytest.raises(ValueError, match="Chroma"):
        v4.normalize(root, tmp_path / "again", prepare.local_file)


def chained(count):
    return dict(chart(), chains=[{"hb": 0.25, "tb": 0.5, "i": 1}], chainsData=[{"tx": 1, "ty": 1, "c": count, "s": 1}])


def test_single_slice_chain_is_a_valid_head_without_links():
    # Issue #6, "Right Round": the format documents 1 as a chain with no links.
    assert v4native.chart(chained(1), 2) == len(chart()["colorNotes"])
    assert v4native.chart(chained(3), 2) == len(chart()["colorNotes"]) + 2
    for bad in (0, -1, 129, 1.0, True):
        with pytest.raises(ValueError, match="chainsData.c"):
            v4native.chart(chained(bad), 2)
    data = {"version": "3.3.0", "colorNotes": [{"b": 1, "x": 1, "y": 0, "c": 0, "d": 1, "a": 0}],
            "burstSliders": [{"b": 1, "c": 0, "x": 1, "y": 0, "d": 1, "tb": 1.5, "tx": 1, "ty": 2, "sc": 1, "s": 1}]}
    converted, _ = v3native.convert(data, audio(), 12)
    assert converted["chainsData"][0]["c"] == 1 and prepare.note_count(converted) == 1


@pytest.mark.parametrize("value,ok", [({}, True), ({"_keywords": []}, True),
                                       ({"_keywords": [{"_keyword": "SECRET"}]}, False), ({"_other": []}, False)])
def test_only_an_empty_v2_keyword_filter_is_inert(value, ok):
    data = {"_version": "2.2.0", "_notes": [], "_obstacles": [], "_events": [], "_specialEventsKeywordFilters": value}
    if ok:
        assert v2.convert_map(data) == v2.convert_map({k: data[k] for k in ("_version", "_notes", "_obstacles", "_events")})
    else:
        with pytest.raises(ValueError, match="_specialEventsKeywordFilters"):
            v2.convert_map(data)


def test_v4_audio_accepts_the_same_fast_bpm_regions_as_v3():
    data = dict(audio(), bpmData=[{"si": 0, "ei": 44100, "sb": 0, "eb": 1}, {"si": 44100, "ei": 45100, "sb": 1, "eb": 2},
                                  {"si": 45100, "ei": 88200, "sb": 2, "eb": 3}])
    assert v4.tempo_events(data)[1]["m"] == pytest.approx(2646)
    assert v4native.audio(data) == 3


@needs_ffmpeg
def test_inert_chart_indices_do_not_block_maps_that_need_native_chains(song, tmp_path):
    def chain(data):
        data.update(_beatmapColorSchemeIdx=0, _environmentNameIdx=0, burstSliders=[
            {"b": 4, "c": 0, "x": 2, "y": 0, "d": 1, "tb": 4.5, "tx": 2, "ty": 2, "sc": 3, "s": 1}])

    edit(song / "Hard.dat", chain)
    assert additive_convert.convert(song, tmp_path).report["note_counts"]["Hard"] == 11
    edit(song / "Hard.dat", lambda data: data.update(_environmentNameIdx=1))
    (tmp_path / "again").mkdir()
    with pytest.raises(additive_convert.NeedsApproval, match="_environmentNameIdx"):
        additive_convert.convert(song, tmp_path / "again")


@needs_ffmpeg
def test_empty_placeholder_difficulty_is_reported_when_another_chart_needs_native_data(song, tmp_path):
    edit(song / "Easy.dat", lambda data: data.update(colorNotes=[]))
    edit(song / "Hard.dat", lambda data: data.update(burstSliders=[
        {"b": 4, "c": 0, "x": 2, "y": 0, "d": 1, "tb": 4.5, "tx": 2, "ty": 2, "sc": 3, "s": 1}]))
    result = additive_convert.convert(song, tmp_path)
    assert "Easy" not in result.report["note_counts"] and len(result.report["note_counts"]) == 4
    assert result.notices == ["Not installed: Easy (no playable objects)"]


@needs_ffmpeg
def test_v4_empty_placeholder_difficulty_is_reported(tmp_path):
    root, _ = source(tmp_path)
    (root / "ExpertPlus.dat").write_text(json.dumps(chained(3)))
    (root / "Easy.dat").write_text(json.dumps({"version": "4.1.0", "colorNotes": [], "colorNotesData": []}))
    edit(root / "Info.dat", lambda info: info["difficultyBeatmaps"].append(
        dict(info["difficultyBeatmaps"][0], difficulty="Easy", beatmapDataFilename="Easy.dat")))
    result = additive_convert.convert(root, tmp_path)
    assert result.report["note_counts"] == {"ExpertPlus": 4}
    assert result.notices == ["Not installed: Easy (no playable objects)"]


def test_unsupported_characteristic_is_named_and_still_refuses_the_pack():
    with pytest.raises(ValueError, match="Lawless Expert; the whole pack is refused"):
        additive_modes.key("Lawless", "Expert")


@needs_ffmpeg
def test_convert_separates_bad_maps_from_host_problems(song, tmp_path, monkeypatch):
    original = snapshot(song)
    edit(song / "Info.dat", lambda info: info.pop("_songFilename"))
    with pytest.raises(ValueError, match="malformed map data: missing '_songFilename'"):
        additive_convert.convert(song, tmp_path)
    (song / "Info.dat").write_bytes(original["Info.dat"])
    (song / "probe.wav").write_bytes(b"not audio")
    with pytest.raises(ValueError, match="audio could not be decoded"):
        additive_convert.convert(song, tmp_path)
    (song / "probe.wav").write_bytes(original["probe.wav"])
    monkeypatch.setenv("PATH", str(tmp_path / "no-tools"))
    with pytest.raises(FileNotFoundError):
        additive_convert.convert(song, tmp_path)


@needs_ffmpeg
def test_map_check_agrees_with_the_importer_for_non_wall_blockers(tmp_path, monkeypatch):
    root, _ = source(tmp_path)
    (root / "beatsaver-metadata.json").write_text(json.dumps({"versions": [{"hash": "c" * 40}]}))
    monkeypatch.setattr(core, "download", lambda *args: root)
    monkeypatch.setattr(core, "FTP", lambda: pytest.fail("No console contact for a public archive check"))
    assert companion_api.check_map("123ab")["blockers"] == []
    (root / "ExpertPlus.dat").write_text(json.dumps(chained(0)))
    result = companion_api.check_map("123ab")
    with pytest.raises(ValueError) as refusal:
        additive_convert.convert(root, tmp_path)
    assert result["blockers"] == [str(refusal.value)] and "chainsData.c" in result["blockers"][0]


def test_conversion_loads_no_native_audio_or_unity_library():
    # The check runs inside the HTTP server; native imports belong to isolated workers only.
    code = ("import sys;sys.path.insert(0,sys.argv[1]);import additive_convert;"
            "print([m for m in ('UnityPy','soundfile','numpy','fsb5','PIL') if m in sys.modules])")
    out = subprocess.run([sys.executable, "-c", code, str(ROOT / "tools")], capture_output=True, text=True, check=True)
    assert out.stdout.strip() == "[]"
