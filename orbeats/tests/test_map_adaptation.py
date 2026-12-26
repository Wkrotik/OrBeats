"""Maps that need changes: what is altered, what stays identical and what the user approves.

Synthetic charts only; no game inputs, network or console.
"""

import hashlib
import json
import shutil

import additive_companion as core
import additive_convert
import import_v3_additive as v3
import import_v4_additive as v4
import prepare_additive_bundle as prepare
import pytest
import score_source
from additive_adapt import Chart, Report, _join, _turn
from test_additive_v4_import import source as v4_source

pytestmark = pytest.mark.skipif(not shutil.which("ffmpeg"), reason="ffmpeg required")
LEVELS = ["Easy", "Normal", "Hard", "Expert", "ExpertPlus"]


@pytest.fixture
def song(tmp_path):
    folder = tmp_path / "source"
    prepare.generate_probe(folder)
    return folder


def edit(path, change):
    data = json.loads(path.read_text())
    change(data)
    path.write_text(json.dumps(data))


def entry(info, level):
    return next(e for e in info["_difficultyBeatmapSets"][0]["_difficultyBeatmaps"] if e["_difficulty"] == level)


def attempt(song, tmp_path, name="work", approval=""):
    work = tmp_path / name
    work.mkdir()
    return additive_convert.convert(song, work, approval=approval)


def ask(song, tmp_path, name="ask"):
    with pytest.raises(additive_convert.NeedsApproval) as caught:
        attempt(song, tmp_path, name)
    return caught.value


def chart(converted, level):
    return json.loads((converted.folder / f"{level}.dat").read_bytes())


def test_exact_map_never_asks(song, tmp_path):
    result = attempt(song, tmp_path)
    assert (result.changes, result.approval) == ([], "")


def test_effects_are_removed_only_after_agreeing_and_notes_stay_identical(song, tmp_path):
    exact = attempt(song, tmp_path, "exact")
    edit(song / "Info.dat", lambda i: entry(i, "Hard").update(_customData={"_suggestions": ["Chroma"]}))
    edit(song / "Hard.dat", lambda d: (d["colorNotes"][0].update(customData={"color": [1, 0, 0]}),
                                       d.update(customData={"environment": [{"id": "x", "active": False}]})))
    before = {p.name: p.read_bytes() for p in song.iterdir()}
    question = ask(song, tmp_path)
    assert len(question.changes) == 1 and "Chroma" in question.changes[0] and "Hard" in question.changes[0]
    result = attempt(song, tmp_path, "agreed", question.approval)
    assert result.changes == question.changes
    for level in LEVELS:
        assert chart(result, level)["colorNotes"] == chart(exact, level)["colorNotes"]
    assert "customData" not in json.dumps(chart(result, "Hard"))
    assert {p.name: p.read_bytes() for p in song.iterdir()} == before


@pytest.mark.parametrize("mod", ["Noodle Extensions", "Mapping Extensions", "Some Future Mod"])
def test_a_difficulty_that_requires_a_gameplay_mod_is_left_out_not_flattened(song, tmp_path, mod):
    edit(song / "Info.dat", lambda i: entry(i, "Expert").update(_customData={"_requirements": [mod]}))
    question = ask(song, tmp_path)
    assert question.changes[0].startswith("Leaves out Expert") and mod in question.changes[0]
    result = attempt(song, tmp_path, "agreed", question.approval)
    assert set(result.report["note_counts"]) == set(LEVELS) - {"Expert"}


def test_a_map_without_any_playable_difficulty_is_refused_not_offered(song, tmp_path):
    def require(info):
        for level in LEVELS:
            entry(info, level)["_customData"] = {"_requirements": ["Noodle Extensions"]}

    edit(song / "Info.dat", require)
    with pytest.raises(ValueError, match="No difficulty can be installed.*Noodle Extensions") as caught:
        attempt(song, tmp_path)
    assert not isinstance(caught.value, additive_convert.NeedsApproval)


def test_an_invalid_chart_is_left_out_with_its_own_reason_and_the_rest_installs(song, tmp_path):
    edit(song / "Normal.dat", lambda d: d["colorNotes"][0].update(x=9))
    question = ask(song, tmp_path)
    assert len(question.changes) == 1 and question.changes[0].startswith("Leaves out Normal: ")
    assert "Normal" not in attempt(song, tmp_path, "agreed", question.approval).report["note_counts"]


def test_approval_covers_only_the_files_and_changes_that_were_shown(song, tmp_path):
    edit(song / "Hard.dat", lambda d: d["colorNotes"][0].update(customData={"color": [1, 0, 0]}))
    first = ask(song, tmp_path)
    assert ask(song, tmp_path, "again").approval == first.approval  # Reproducible between check and install.
    edit(song / "Easy.dat", lambda d: d["colorNotes"][0].update(customData={"color": [1, 0, 0]}))
    with pytest.raises(additive_convert.NeedsApproval) as caught:
        attempt(song, tmp_path, "stale", first.approval)
    assert caught.value.approval != first.approval
    # The same list of changes on different notes is a different map version.
    second = caught.value
    edit(song / "Easy.dat", lambda d: d["colorNotes"][1].update(y=1))
    with pytest.raises(additive_convert.NeedsApproval) as caught:
        attempt(song, tmp_path, "newer", second.approval)
    assert caught.value.changes == second.changes


def test_objects_after_the_song_are_counted_and_the_rest_is_untouched(song, tmp_path):
    exact = attempt(song, tmp_path, "exact")
    edit(song / "Hard.dat", lambda d: d["colorNotes"].append({"b": 500, "x": 0, "y": 0, "c": 0, "d": 1, "a": 0}))
    question = ask(song, tmp_path)
    assert question.changes == ["Removes 1 note outside the song's length (Hard)"]
    result = attempt(song, tmp_path, "agreed", question.approval)
    assert chart(result, "Hard")["colorNotes"] == chart(exact, "Hard")["colorNotes"]


def test_angles_beyond_one_turn_keep_their_direction_and_are_reported():
    rows, report = [{"a": 270}, {"a": -540}, {"a": 45}, {"a": True}, {}], Report()
    _turn(Chart("Standard", "Hard", {}, {}), report, rows)
    assert report.lines(["Hard", "Easy"]) == ["Rewrites 2 note angles as the same angle within one turn (Hard)"]
    assert rows == [{"a": -90}, {"a": -180}, {"a": 45}, {"a": True}, {}]


def test_host_problems_are_never_reported_as_the_maps_fault(song, tmp_path, monkeypatch):
    def missing(*args, **kwargs):
        raise FileNotFoundError("ffmpeg")

    monkeypatch.setattr(v3, "decode_audio", missing)
    with pytest.raises(FileNotFoundError):
        attempt(song, tmp_path)


def test_check_reports_the_code_that_the_installer_accepts(song, tmp_path, monkeypatch):
    edit(song / "Hard.dat", lambda d: d["colorNotes"][0].update(customData={"color": [1, 0, 0]}))
    (song / "beatsaver-metadata.json").write_text(json.dumps({"versions": [{"hash": "b" * 40}]}))
    monkeypatch.setattr(core, "download", lambda *args: song)
    monkeypatch.setattr(core, "FTP", lambda: pytest.fail("No console contact for a public archive check"))
    result = core.check_map("123ab")
    assert result["blockers"] == [] and len(result["changes"]) == 1 and result["hash"] == "b" * 40
    assert attempt(song, tmp_path, "agreed", result["approval"]).changes == result["changes"]


def test_difficulty_lists_read_naturally():
    assert _join(["Expert", "Lawless Easy", "Lawless Hard"]) == "Expert, Lawless (Easy, Hard)"
    assert _join(["90Degree " + name for name in ("Easy", "Normal", "Hard", "Expert", "Expert+")]) == "all 90Degree"


def test_v4_leaderboard_hash_comes_from_the_published_files(tmp_path):
    root, _ = v4_source(tmp_path)
    info = (root / "Info.dat").read_bytes()
    published = hashlib.sha1(info)
    for name in v4.references(json.loads(info)):
        published.update((root / name).read_bytes())
    converted = attempt(root, tmp_path)
    assert score_source.original_hash(root, v4.references, prepare.local_file) == published.hexdigest()
    assert score_source.original_hash(converted.source, v4.references, prepare.local_file) != published.hexdigest()
