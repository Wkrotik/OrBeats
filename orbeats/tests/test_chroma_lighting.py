"""Chroma lighting redrawn with the game's own lights. Synthetic charts only."""

import copy
import json
import shutil

import additive_chroma as chroma
import additive_convert
import import_v2_additive as v2
import prepare_additive_bundle as prepare
import pytest

COLOURS = [[0, 0, 1], [1, 0, 0], [1, 1, 1]]  # Right, left and white.
GREEN, ORANGE, PINK, TEAL = [0, 1, 0, 1], [1, 0.5, 0, 1], [1, 0, 0.7, 1], [0, 0.8, 0.8, 1]


def light(beat, colour=None, lane=1, value=1, brightness=1, **custom):
    if colour:
        custom["color"] = colour
    return {"b": beat, "et": lane, "i": value, "f": brightness, **({"customData": custom} if custom else {})}


def chart(events):
    return {"version": "3.3.0", "basicBeatmapEvents": events}


def redraw(events, colours=COLOURS):
    result = chroma.redraw([chart(events)], colours)
    return result, result and result.shows[0]


def colour_at(result, show, beat, lane=1):
    """Independent reading of the written events: last event of the lane, in the colours active then."""
    _, _, value, strength = [e for e in show.events if e[1] == lane and e[0] <= beat][-1]
    boosted = [on for start, on in show.boosts if start <= beat][-1:] == [True]
    if not value:
        return [0, 0, 0]
    name = ("_envColorRight", "_envColorLeft", "_envColorWhite")[(value - 1) // 4] + ("Boost" if boosted else "")
    return [result.palette[name][c] * strength for c in "rgb"]


def test_custom_colours_are_shown_in_the_colours_of_the_map():
    wanted = [GREEN, ORANGE, PINK, TEAL]
    result, show = redraw([light(beat, wanted[beat // 10 % 4]) for beat in range(0, 80)])
    assert result.after < 0.01 * result.before
    for beat in range(0, 80):
        assert colour_at(result, show, beat + 0.5) == pytest.approx(wanted[beat // 10 % 4][:3], abs=0.05)
    assert show.painted == 80 and len(show.events) < 20  # Repeating the same light is not another event.


def test_single_lamps_become_their_share_of_the_lane_instead_of_flashing_all_of_it():
    # A running light: one of four lamps at a time, each switched off again by its own event.
    events = []
    for beat in range(40):
        events += [light(beat, GREEN, lightID=[beat % 4 + 1]), light(beat, value=0, lightID=[(beat - 1) % 4 + 1])]
    result, show = redraw(events)
    assert colour_at(result, show, 20.5) == pytest.approx([0, 0.25, 0], abs=0.02)
    assert not any(value == 0 for _, _, value, _ in show.events)


def test_ramps_that_touch_the_next_event_still_ramp():
    ramp = {"_duration": 1, "_startColor": GREEN, "_endColor": [0, 0, 0, 0], "_easing": "easeLinear"}
    events = [{"_time": beat, "_type": 1, "_value": 1, "_customData": {"_lightGradient": ramp}} for beat in range(30)]
    result = chroma.redraw([{"_version": "2.2.0", "_events": events}], COLOURS)
    kinds = {round(beat % 1, 2): ((value - 1) % 4 + 1, strength) for beat, _, value, strength in result.shows[0].events if beat < 29}
    assert kinds[0.0] == (chroma.ON, pytest.approx(1, abs=0.01))
    assert kinds[1.0] == (chroma.TRANSITION, pytest.approx(0, abs=0.01))


def test_a_dark_start_keeps_its_fade_in_and_an_off_ends_a_fade():
    events = []
    for beat in range(0, 80, 4):
        events += [light(beat, [0, 0, 0, 0]), light(beat + 1, GREEN, value=4), light(beat + 2, GREEN, value=3), light(beat + 2.5, value=0)]
    _, show = redraw(events)
    cycle = [(beat - 40, value and (value - 1) % 4 + 1) for beat, _, value, _ in show.events if 40 <= beat < 44]
    assert cycle == [(0, chroma.ON), (1, chroma.TRANSITION), (2, chroma.FADE), (2.5, chroma.OFF)]


def test_lights_that_stay_on_keep_their_colour_when_the_colour_set_switches():
    events = [light(0, GREEN, lane=0)]
    events += [light(beat, (ORANGE, PINK, [0.2, 0.2, 1, 1], [1, 0, 0, 1])[beat // 16 % 4]) for beat in range(0, 80)]
    result, show = redraw(events)
    assert show.boosts
    for beat, _ in show.boosts:
        assert colour_at(result, show, beat + 0.01, lane=0) == pytest.approx(GREEN[:3], abs=0.25)


@pytest.mark.parametrize("events,colours", [
    ([light(beat) for beat in range(50)], COLOURS),  # No Chroma at all.
    ([light(beat, [0, 0, 1, 1]) for beat in range(50)], COLOURS),  # Chroma repeats the normal colour.
    ([light(beat, GREEN) for beat in range(5)], COLOURS),  # Too little to choose colours for the whole song.
    ([light(beat, GREEN if beat % 2 else None) for beat in range(80)], None),  # Unknown stage colours matter.
])
def test_the_original_events_stay_when_redrawing_gains_little(events, colours):
    assert redraw(events, colours)[0] is None


def test_group_lights_are_never_recoloured():
    data = chart([light(beat, GREEN) for beat in range(50)])
    data["lightColorEventBoxGroups"] = [{"b": 0, "g": 0, "e": []}]
    assert chroma.redraw([data], COLOURS) is None


@pytest.mark.parametrize("custom", [
    {"color": "green"}, {"color": [1, 2]}, {"color": [float("nan"), 0, 0]}, {"color": [True, 0, 0]}, {"lightID": "x"},
    {"lightID": []}, {"_lightGradient": {"_duration": -1}}, {"_lightGradient": {"_startColor": [1]}}, {"color": [-5, -5, -5]},
])
def test_malformed_mod_data_is_ignored_not_fatal(custom):
    data = chart([light(beat, GREEN) for beat in range(50)] + [dict(light(51), customData=custom)])
    before = copy.deepcopy(data)
    result = chroma.redraw([data], COLOURS)
    assert result and all(0 <= e[3] <= chroma.MAX_BRIGHTNESS and 0 <= e[2] <= 12 for e in result.shows[0].events)
    assert json.dumps(data) == json.dumps(before)


@pytest.mark.skipif(not shutil.which("ffmpeg"), reason="ffmpeg required")
@pytest.mark.parametrize("old_format", [False, True])
def test_redrawn_map_passes_the_strict_importer_and_names_the_change(tmp_path, old_format):
    song = tmp_path / "source"
    prepare.generate_probe(song)
    path = song / "Hard.dat"
    data = json.loads(path.read_text())
    lights = [light(beat / 4, (GREEN, ORANGE)[beat // 8 % 2]) for beat in range(70)] + [light(2, lane=8, value=1), light(9000, GREEN)]
    if old_format:
        data = {"_version": "2.5.0", "_obstacles": [], "_notes": [
            {"_time": n["b"], "_lineIndex": n["x"], "_lineLayer": n["y"], "_type": n["c"], "_cutDirection": n["d"]} for n in data["colorNotes"]],
            "_events": [{"_time": e["b"], "_type": e["et"], "_value": e["i"], "_floatValue": e["f"],
                         "_customData": {"_" + k: v for k, v in e.get("customData", {}).items()}} for e in lights]}
    else:
        data["basicBeatmapEvents"] = lights
    path.write_text(json.dumps(data))
    info = json.loads((song / "Info.dat").read_text())
    info["_difficultyBeatmapSets"][0]["_difficultyBeatmaps"][2]["_customData"] = {"_suggestions": ["Chroma"]}
    (song / "Info.dat").write_text(json.dumps(info))
    (tmp_path / "ask").mkdir()
    with pytest.raises(additive_convert.NeedsApproval) as question:
        additive_convert.convert(song, tmp_path / "ask")
    changes = question.value.changes
    assert any(c.startswith("Redraws 71 Chroma light effects") and c.endswith("(Hard)") for c in changes)
    assert sum("Chroma:" in c for c in changes) == 1 and not any("custom light, note" in c for c in changes)
    (tmp_path / "work").mkdir()
    result = additive_convert.convert(song, tmp_path / "work", approval=question.value.approval)
    drawn = json.loads((result.folder / "Hard.dat").read_text())
    assert {e["et"] for e in drawn["basicBeatmapEvents"]} == {1, 8}  # Ring spins are untouched.
    assert max(e["b"] for e in drawn["basicBeatmapEvents"]) < 100
    assert len(drawn["colorNotes"]) == 9


def test_v2_colour_boosts_reach_the_list_where_the_game_reads_them():
    data = {"_version": "2.5.0", "_notes": [], "_obstacles": [], "_events": [
        {"_time": 1, "_type": 5, "_value": 1}, {"_time": 2, "_type": 1, "_value": 1}, {"_time": 3, "_type": 5, "_value": 0}]}
    out = v2.convert_map(data)
    assert out["colorBoostBeatmapEvents"] == [{"b": 1, "o": True}, {"b": 3, "o": False}]
    assert [e["et"] for e in out["basicBeatmapEvents"]] == [1]
    data["_events"][0]["_value"] = "1"
    with pytest.raises(ValueError, match="colour boost"):
        v2.convert_map(data)
