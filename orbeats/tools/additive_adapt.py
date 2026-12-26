"""Opt-in changes for a map that cannot be converted 1:1.

Reference behaviour: the adapted map plays like the original does in Beat Saber without
mods. Data the unmodded game ignores is removed, and a difficulty that declares a mod which
moves or adds playable objects is left out instead of being turned into a different chart.
Chroma lighting is the one exception: it is redrawn with the game's own lights when that comes
clearly closer to the original (see additive_chroma).

This module only writes a cleaned copy of the source folder and lists what changed. The
strict importers still have to accept that copy, so no gameplay or lighting rule is relaxed.
"""

from __future__ import annotations

import copy
import json
import math
import shutil
from collections import Counter
from dataclasses import dataclass
from pathlib import Path

import additive_chroma
import import_v2_additive as v2
from additive_lighting import BASIC_LIGHT_EVENT_TYPES, NATIVE_ENVIRONMENTS
from additive_metadata import INFO_FIELDS, check
from additive_modes import DIFFS, MODES
from additive_presentation import COLORS, LEGACY
from import_v3_additive import Tempo
from prepare_additive_bundle import canonical, local_file

# Mods that only change how a map looks. Any other requirement may change what is played.
COSMETIC_MODS = {
    "Chroma": "custom light, note and stage effects",
    "Cinema": "the background video",
}
REDRAWN = "Chroma: colours of single lamps and notes, and custom stage effects"
SUGGESTED_MODS = COSMETIC_MODS | {"Noodle Extensions": "optional note and wall effects"}
MOD_DATA = {
    "environment", "materials", "customEvents", "pointDefinitions", "fakeColorNotes", "fakeBombNotes",
    "fakeObstacles", "fakeBurstSliders", "environmentRemoval", "fogTrack", "settings", "assetBundle",
}
EDITOR_DATA = {
    "time", "bookmarks", "bookmarksUseOfficialBpmEvents", "lighter", "BPMChanges", "bpmChanges", "atlasBeatsMap",
    "requirements", "suggestions",
}
# Real timing or gameplay channels are never discarded as unknown lights: 100 BPM, 1000 NJS.
TIMING_EVENTS = {100, 1000}
ROTATION_EVENTS = {14, 15}
WALL = {"x": (-4, 7), "y": (0, 2), "w": (1, 4), "h": (1, 5)}
V2_FIELDS = {
    "_notes": {"_time", "_lineIndex", "_lineLayer", "_type", "_cutDirection"},
    "_obstacles": {"_time", "_lineIndex", "_type", "_duration", "_width"},
    "_events": {"_time", "_type", "_value", "_floatValue"},
}
V3_FIELDS = {
    "colorNotes": set("bxycda"),
    "bombNotes": set("bxy"),
    "obstacles": set("bxydwh"),
    "sliders": {"b", "c", "x", "y", "d", "mu", "tb", "tx", "ty", "tc", "tmu", "m"},
    "burstSliders": {"b", "c", "x", "y", "d", "tb", "tx", "ty", "sc", "s"},
    "basicBeatmapEvents": {"b", "et", "i", "f"},
    "colorBoostBeatmapEvents": {"b", "o"},
    "rotationEvents": {"b", "e", "r"},
}
V3_BOXES = {
    "lightColorEventBoxGroups": "e",
    "lightRotationEventBoxGroups": "l",
    "lightTranslationEventBoxGroups": "l",
    "vfxEventBoxGroups": "l",
}
V4_FIELDS = {
    "colorNotes": set("bri"),
    "bombNotes": set("bri"),
    "obstacles": set("bri"),
    "arcs": {"hb", "tb", "hr", "tr", "hi", "ti", "ai"},
    "chains": {"hb", "tb", "hr", "tr", "i", "ci"},
    "colorNotesData": set("xycda"),
    "bombNotesData": set("xy"),
    "obstaclesData": set("xydwh"),
}
# {n} is the total count, {s} its plural ending and {detail} a name.
TEXT = {
    "effects": "Removes {detail}",
    "chroma": "Redraws {n} Chroma light effect{s} with the six light colours of the PS4",
    "metadata": "Ignores unrecognised details that the unmodded game does not use: {detail}",
    "version": "Reads the chart as format 2.0, because it does not state its version",
    "angle": "Rewrites {n} note angle{s} as the same angle within one turn",
    "colour": "Dims custom colours that are brighter than the PS4 allows",
    "colour_bad": "Removes custom colours that cannot be read",
    "palette": "Uses the Standard colours of the same difficulty, because the PS4 keeps one set for both",
    "rotation": "Removes {n} rotation event{s} that only work in 90° and 360° charts",
    "event": "Removes {n} light event{s} of a kind the PS4 does not have",
    "unknown_note": "Removes {n} note entr{y} of an unknown type",
    "wall": "Removes {n} wall{s} the PS4 cannot place",
    "late_lights": "Removes {n} light event{s} outside the song's length",
    "late_notes": "Removes {n} note{s} outside the song's length",
    "late_bombs": "Removes {n} bomb{s} outside the song's length",
    "late_walls": "Removes or shortens {n} wall{s} running past the end of the song",
    "stage": "Uses {detail} instead of the original stage",
    "stage_lights": "Uses {detail}, without the group lighting made for the original stage",
}
UNNAMED_EFFECTS = "mod effects stored in the chart"


def _join(names):
    """Merge ('Lawless Easy', 'Lawless Hard', 'Expert') into 'Expert, Lawless (Easy, Hard)'."""
    modes: dict[str, list[str]] = {}
    for name in names:
        mode, _, label = name.rpartition(" ")
        modes.setdefault(mode, []).append(label)
    plain = modes.pop("", [])
    return ", ".join(plain + [f"all {mode}" if len(labels) == len(DIFFS) else f"{mode} ({', '.join(labels)})"
                              for mode, labels in modes.items()])


@dataclass
class Chart:
    """One difficulty while it is being cleaned."""

    mode: str
    difficulty: str
    entry: dict
    data: dict
    light: dict | None = None
    environment: str | None = None
    raw: dict | None = None  # The untouched chart, for effects that are redrawn instead of removed.
    last: float = 0.0  # Final beat inside the song.

    @property
    def name(self):
        label = self.difficulty.replace("ExpertPlus", "Expert+")
        return label if self.mode == "Standard" else f"{self.mode} {label}"


class Report:
    """Collect changes per difficulty and render them as short, merged sentences."""

    def __init__(self):
        self.found: dict[tuple[str, str], dict[str, int]] = {}
        self.dropped: dict[str, list[str]] = {}

    def add(self, code, where="", count=1, detail=""):
        if count:
            places = self.found.setdefault((code, detail), {})
            places[where] = places.get(where, 0) + count

    def rename(self, code, where, old, new):
        count = self.found.get((code, old), {}).pop(where, 0)
        self.add(code, where, count, new)

    def drop(self, chart, reason):
        self.dropped.setdefault(reason, []).append(chart.name)

    def refusals(self):
        return [f"{_join(names)}: {reason}" for reason, names in self.dropped.items()]

    def lines(self, kept):
        out = ["Leaves out " + line for line in self.refusals()]
        named = {name for (code, detail), places in self.found.items() if code == "effects" and detail != UNNAMED_EFFECTS
                 for name in places}
        for (code, detail), places in self.found.items():
            if detail == UNNAMED_EFFECTS:
                places = {name: n for name, n in places.items() if name not in named}
            places = {name: n for name, n in places.items() if name in kept or not name}
            if places:
                n = sum(places.values())
                text = TEXT[code].format(n=n, s="" if n == 1 else "s", y="y" if n == 1 else "ies", detail=detail)
                everywhere = "" in places or set(places) == set(kept)
                out.append(text + ("" if everywhere else f" ({_join(places)})"))
        return out


def _objects(value):
    return [item for item in value if isinstance(item, dict)] if isinstance(value, list) else []


def _number(value):
    return type(value) in (int, float) and math.isfinite(value)


def _keep_fields(chart, report, table, fields):
    """Remove per-object fields that exist only for mods or editors."""
    for key, allowed in fields.items():
        for item in _objects(table.get(key)):
            for name in set(item) - allowed:
                value = item.pop(name)
                if name in ("customData", "_customData") and value:
                    report.add("effects", chart.name, detail=UNNAMED_EFFECTS)
                elif value and name not in ("customData", "_customData"):
                    report.add("metadata", chart.name, detail=name[:60])


def _strip_nested(chart, report, value):
    """Remove mod data that is stored inside group lights, keeping the vanilla light itself."""
    for item in value if isinstance(value, list) else ():
        if isinstance(item, dict):
            for key in ("customData", "_customData"):
                if item.pop(key, None):
                    report.add("effects", chart.name, detail=UNNAMED_EFFECTS)
            for nested in item.values():
                _strip_nested(chart, report, nested)


def _chart_metadata(chart, report, table, known):
    for key in ("customData", "_customData"):
        custom = table.pop(key, None)
        for name, value in custom.items() if isinstance(custom, dict) else ():
            plain = name.removeprefix("_")
            if plain in MOD_DATA and value:
                report.add("effects", chart.name, detail=UNNAMED_EFFECTS)
            elif plain not in MOD_DATA | EDITOR_DATA and value:
                report.add("metadata", chart.name, detail=name[:60])
    for name in set(table) - known:
        if table.pop(name):
            report.add("metadata", chart.name, detail=name[:60])


def _filter(chart, report, table, key, code, keep):
    items = table.get(key)
    if not isinstance(items, list):
        return
    kept = [item for item in items if not isinstance(item, dict) or keep(item)]
    report.add(code, chart.name, len(items) - len(kept))
    table[key] = kept


def _outside(beat, last):
    """Missing or malformed beats are left for the strict importer to reject."""
    return _number(beat) and not 0 <= beat <= last


def _trim_walls(chart, report, table, key, beat, duration, last):
    kept, changed = [], 0
    for wall in _objects(table.get(key)):
        start, length = wall.get(beat, 0), wall.get(duration, 0)
        if _outside(start, last) or (_number(length) and length < 0):
            changed += 1
            continue
        if _number(start) and _number(length) and start + length > last:
            wall[duration] = max(0, last - start)
            changed += 1
        kept.append(wall)
    report.add("late_walls", chart.name, changed)
    if key in table:
        table[key] = kept


def _impossible_wall(wall):
    size = {k: wall.get(k, 0) for k in WALL}
    return all(type(v) is int for v in size.values()) and (
        any(not low <= size[k] <= high for k, (low, high) in WALL.items()) or size["x"] + size["w"] > 8
    )


def _turn(chart, report, rows):
    """Euler angles repeat every 360 degrees, so this never changes how a note is cut."""
    for row in _objects(rows):
        angle = row.get("a", 0)
        if type(angle) in (int, float) and math.isfinite(angle) and not -180 <= angle <= 180:
            row["a"] = (angle + 180) % 360 - 180
            report.add("angle", chart.name)


def clean_v2(chart, report, last):
    data = chart.data
    known = {
        "_version", "_notes", "_obstacles", "_events", "_BPMChanges", "_bookmarks", "_waypoints", "_sliders",
        "_specialEventsKeywordFilters",
    }
    _chart_metadata(chart, report, data, known)
    _keep_fields(chart, report, data, V2_FIELDS)
    _filter(chart, report, data, "_notes", "unknown_note", lambda n: n.get("_type") in (0, 1, 3))
    if chart.mode not in ("90Degree", "360Degree"):
        _filter(chart, report, data, "_events", "rotation", lambda e: e.get("_type") not in ROTATION_EVENTS)
    known_events = set(range(16)) | TIMING_EVENTS
    _filter(
        chart, report, data, "_events", "event",
        lambda e: type(e.get("_type")) is not int or e["_type"] in known_events,
    )

    def placeable(wall):
        fields = (wall.get("_lineIndex"), wall.get("_width"), wall.get("_type"))
        if v2.is_empty_wall_placeholder(wall) or any(type(v) is not int for v in fields):
            return True
        x, width, kind = fields
        return kind in (0, 1) and not _impossible_wall({"x": x, "y": 0, "w": width, "h": 5})

    _filter(chart, report, data, "_obstacles", "wall", placeable)
    _filter(chart, report, data, "_events", "late_lights", lambda e: not _outside(e.get("_time"), last))
    _filter(chart, report, data, "_notes", "late_bombs", lambda n: n.get("_type") != 3 or not _outside(n.get("_time"), last))
    _filter(chart, report, data, "_notes", "late_notes", lambda n: not _outside(n.get("_time"), last))
    _trim_walls(chart, report, data, "_obstacles", "_time", "_duration", last)


def _trim_boxes(chart, report, groups, events, beat_of, last):
    """Remove group-light steps after the end, and only the boxes that this empties."""
    kept, removed = [], 0
    for group in _objects(groups):
        start = group.get("b", 0)
        if not _number(start):
            kept.append(group)
            continue
        boxes = []
        for box in _objects(group.get("e")):
            steps = box.get(events)
            if not isinstance(steps, list):
                boxes.append(box)
                continue
            inside = [s for s in steps if not _outside(start + beat_of(s), last)]
            removed += len(steps) - len(inside)
            if inside or not steps:
                box[events] = inside
                boxes.append(box)
        if boxes or not group.get("e"):
            group["e"] = boxes
            if _outside(start, last):
                removed += 1
            else:
                kept.append(group)
    report.add("late_lights", chart.name, removed)
    return kept


def _step_beat(step):
    beat = step.get("b", 0) if isinstance(step, dict) else 0
    return beat if _number(beat) else 0


def clean_v3(chart, report, last):
    data = chart.data
    known = {
        "version", *V3_FIELDS, *V3_BOXES, "bpmEvents", "waypoints", "_fxEventsCollection", "basicEventTypesWithKeywords",
        "useNormalEventsAsCompatibleEvents",
    }
    _chart_metadata(chart, report, data, known)
    _keep_fields(chart, report, data, V3_FIELDS)
    for key in V3_BOXES:
        _strip_nested(chart, report, data.get(key))
    _turn(chart, report, data.get("colorNotes"))
    if chart.mode not in ("90Degree", "360Degree"):
        report.add("rotation", chart.name, len(_objects(data.pop("rotationEvents", None))))
        _filter(chart, report, data, "basicBeatmapEvents", "rotation", lambda e: e.get("et") not in ROTATION_EVENTS)
    known_events = BASIC_LIGHT_EVENT_TYPES | ROTATION_EVENTS | TIMING_EVENTS
    _filter(
        chart, report, data, "basicBeatmapEvents", "event",
        lambda e: type(e.get("et", 0)) is not int or e.get("et", 0) in known_events,
    )
    _filter(chart, report, data, "obstacles", "wall", lambda w: not _impossible_wall(w))
    for key in ("basicBeatmapEvents", "colorBoostBeatmapEvents", "rotationEvents"):
        _filter(chart, report, data, key, "late_lights", lambda e: not _outside(e.get("b", 0), last))
    for key, code in (("colorNotes", "late_notes"), ("bombNotes", "late_bombs")):
        _filter(chart, report, data, key, code, lambda n: not _outside(n.get("b", 0), last))
    for key in ("sliders", "burstSliders"):
        _filter(
            chart, report, data, key, "late_notes",
            lambda n: not _outside(n.get("b", 0), last) and not _outside(n.get("tb", 0), last),
        )
    _trim_walls(chart, report, data, "obstacles", "b", "d", last)
    effects = data.get("_fxEventsCollection")
    for key, events in V3_BOXES.items():
        if not data.get(key):
            continue

        def beat_of(step, floats=key == "vfxEventBoxGroups"):
            if floats and type(step) is int and isinstance(effects, dict):
                table = effects.get("_fl") or effects.get("_il") or []
                step = table[step] if 0 <= step < len(table) else {}
            return _step_beat(step)

        data[key] = _trim_boxes(chart, report, data[key], events, beat_of, last)


def clean_v4(chart, report, last):
    data, light = chart.data, chart.light
    known = {"version", *V4_FIELDS, "arcsData", "chainsData", "njsEvents", "njsEventData", "rotationEvents"}
    _chart_metadata(chart, report, data, known)
    _keep_fields(chart, report, data, V4_FIELDS)
    _turn(chart, report, data.get("colorNotesData"))
    rows = data.get("obstaclesData") if isinstance(data.get("obstaclesData"), list) else []

    def row(wall):
        i = wall.get("i", 0)
        return rows[i] if type(i) is int and 0 <= i < len(rows) and isinstance(rows[i], dict) else {"w": 1, "h": 1}

    _filter(chart, report, data, "obstacles", "wall", lambda w: not _impossible_wall(row(w)))
    used = {w.get("i", 0) for w in _objects(data.get("obstacles"))}
    for i, item in enumerate(rows):  # Unused rows are validated too; keep indices stable.
        if i not in used and isinstance(item, dict) and _impossible_wall(item):
            rows[i] = {"w": 1, "h": 1}
    kept, changed = [], 0
    for wall in _objects(data.get("obstacles")):
        start, length = wall.get("b", 0), row(wall).get("d", 0)
        if _outside(start, last) or (_number(length) and length < 0):
            changed += 1
            continue
        if _number(start) and _number(length) and start + length > last:
            rows.append(dict(row(wall), d=max(0, last - start)))
            wall["i"] = len(rows) - 1
            changed += 1
        kept.append(wall)
    if "obstacles" in data:
        data["obstacles"] = kept
        for item in rows:
            if isinstance(item, dict) and _number(item.get("d", 0)):
                item["d"] = min(max(item.get("d", 0), 0), last)
    report.add("late_walls", chart.name, changed)
    for key, code in (("colorNotes", "late_notes"), ("bombNotes", "late_bombs")):
        _filter(chart, report, data, key, code, lambda n: not _outside(n.get("b", 0), last))
    for key in ("arcs", "chains"):
        _filter(
            chart, report, data, key, "late_notes",
            lambda n: not _outside(n.get("hb", 0), last) and not _outside(n.get("tb", 0), last),
        )
    _chart_metadata(chart, report, light, set(light) - {"customData", "_customData"})
    for value in light.values():
        _strip_nested(chart, report, value)
    for key in ("basicEvents", "colorBoostEvents", "waypoints"):
        _keep_fields(chart, report, light, {key: {"b", "i", "r"} if key == "waypoints" else {"b", "i"}})
        _filter(chart, report, light, key, "late_lights", lambda e: not _outside(e.get("b", 0), last))
    if light.get("eventBoxGroups"):
        light["eventBoxGroups"] = _trim_boxes(chart, report, light["eventBoxGroups"], "l", _step_beat, last)


def _colour(value):
    """Scale an overdriven colour down as a whole so that its hue does not shift."""
    if not isinstance(value, dict) or not {"r", "g", "b"} <= set(value):
        return None
    channels = {k: value.get(k, 1) for k in "rgba"}
    if not all(_number(v) for v in channels.values()):
        return None
    peak = max(1, channels["r"], channels["g"], channels["b"])
    return {k: min(1, max(0, v / (1 if k == "a" else peak))) for k, v in channels.items()}


def _colours(table, names, report, where=""):
    for name in names:
        value = table.get(name)
        if value is None or isinstance(value, str):  # InfoV4 hexadecimal colours cannot be overdriven.
            continue
        fixed = _colour(value)
        if fixed is None:
            del table[name]
            report.add("colour_bad", where)
        elif any(fixed[k] != value.get(k, 1) for k in fixed):
            table[name] = fixed
            report.add("colour", where)


def _names(custom, key):
    value = custom.get("_" + key, custom.get(key, []))
    return [str(v)[:80] for v in value] if isinstance(value, list) else []


def _accepted(custom, allowed, report, where=""):
    """Keep only entries that the strict metadata policy already accepts."""
    out = {}
    for key, value in custom.items() if isinstance(custom, dict) else ():
        try:
            check({key: value}, allowed)
            out[key] = value
        except ValueError:
            name = key.removeprefix("_")
            if name in MOD_DATA:
                report.add("effects", where, detail=UNNAMED_EFFECTS)
            elif name not in ("requirements", "suggestions"):
                report.add("metadata", where, detail=key[:60])
    return out


def _mods(chart, custom, report):
    """Return why this difficulty cannot be played unmodded, or None."""
    needed = [name for name in _names(custom, "requirements") if name not in COSMETIC_MODS]
    if needed:
        return "made for " + " and ".join(needed) + ", so it cannot be played without mods"
    for name in dict.fromkeys(_names(custom, "requirements") + _names(custom, "suggestions")):
        report.add("effects", chart.name, detail=f"{name}: {SUGGESTED_MODS.get(name, 'optional effects')}")
    return None


def _stages(charts, report):
    """The PS4 bundle has one stage per song; group lights only fit the stage they were made for."""
    known = Counter(c.environment for c in charts if c.environment in NATIVE_ENVIRONMENTS)
    chosen = known.most_common(1)[0][0] if known else None
    for chart in charts:
        if chart.environment == chosen:
            continue
        boxes = chart.light if chart.light is not None else chart.data
        keys = ("eventBoxGroups",) if chart.light is not None else (*V3_BOXES, "_fxEventsCollection")
        had = any(boxes.get(key) for key in keys)
        for key in keys:
            boxes.pop(key, None)
        if had or chosen:
            stage = f"the {chosen.removesuffix('Environment')} stage" if chosen else "a standard stage"
            report.add("stage_lights" if had else "stage", chart.name, detail=stage)
    return chosen


def _shared_colours(charts, colours, report):
    first = {}
    for chart in charts:
        prior = first.setdefault(chart.difficulty, chart)
        if prior is not chart and colours(prior) != colours(chart):
            colours(chart, colours(prior))
            report.add("palette", chart.name)


def _last_beat(tempo, seconds):
    index = max(i for i, start in enumerate(tempo.seconds) if start <= seconds)
    # Stay clear of rounding when the importer converts this beat back to seconds.
    return tempo.beats[index] + (seconds - tempo.seconds[index]) * tempo.bpms[index] / 60 - 1e-4


def _read(source, name):
    try:
        data = json.loads(local_file(source, name).read_text(encoding="utf-8-sig"))
    except ValueError as exc:
        raise ValueError("the chart file cannot be read") from exc
    if not isinstance(data, dict):
        raise ValueError("the chart file cannot be read")
    return data


def _clean_all(charts, report, limit):
    kept = []
    for chart in charts:
        try:
            chart.raw = _read(*chart.data["load"])
            chart.data = copy.deepcopy(chart.raw)
            chart.last = limit(chart)
            if chart.light is not None:
                chart.light = _read(*chart.light["load"])
                clean_v4(chart, report, chart.last)
            else:
                if not chart.data.get("version") and not chart.data.get("_version") and "_notes" in chart.data:
                    chart.data["_version"] = "2.0.0"
                    report.add("version", chart.name)
                clean = clean_v2 if "_version" in chart.data else clean_v3
                clean(chart, report, chart.last)
            kept.append(chart)
        except (ValueError, TypeError, KeyError, AttributeError) as exc:
            report.drop(chart, str(exc)[:300] or "the chart file cannot be read")
    return kept


def _playable(mode, difficulty):
    if mode not in MODES:
        return f"the PS4 version does not have {str(mode)[:40]} charts"
    return None if difficulty in DIFFS else "unknown difficulty name"


class Adapted:
    """A cleaned copy of one map. `write` can leave out difficulties the importer still refuses."""

    def __init__(self, source, seconds):
        self.source, self.report = Path(source), Report()
        path = next(p for p in self.source.iterdir() if p.name.lower() == "info.dat")
        self.info = json.loads(path.read_text(encoding="utf-8-sig"))
        self.v4 = not str(self.info.get("_version", "")).startswith("2.")
        self.charts = self._collect_v4() if self.v4 else self._collect_v2()
        if self.v4:
            audio = _read(self.source, self.info["audio"]["audioDataFilename"])
            last = max(region["eb"] for region in audio["bpmData"])
            self.charts = _clean_all(self.charts, self.report, lambda chart: last)
        else:
            base = self.info["_beatsPerMinute"]
            self.charts = _clean_all(
                self.charts, self.report,
                lambda chart: _last_beat(Tempo(base, chart.data.get("bpmEvents", [])), seconds),
            )
        self.stage = _stages(self.charts, self.report)
        if not self.v4:
            for level in dict.fromkeys(chart.difficulty for chart in self.charts):
                self._redraw_lights([chart for chart in self.charts if chart.difficulty == level])
        self._share_colours()

    def _collect_v2(self):
        info, charts, seen = self.info, [], set()
        info["_customData"] = _accepted(info.get("_customData", {}), INFO_FIELDS, self.report)
        schemes = info.get("_colorSchemes")
        for scheme in _objects(schemes):
            if isinstance(scheme.get("colorScheme"), dict):
                _colours(scheme["colorScheme"], COLORS, self.report)
        names = info.get("_environmentNames") or []
        for group in info.get("_difficultyBeatmapSets", []):
            for entry in group.get("_difficultyBeatmaps", []):
                chart = Chart(group.get("_beatmapCharacteristicName"), entry.get("_difficulty", ""), entry, {})
                custom = entry.get("_customData") or {}
                reason = _playable(chart.mode, chart.difficulty) or _mods(chart, custom, self.report)
                if (chart.mode, chart.difficulty) in seen:
                    reason = "listed twice"
                if reason:
                    self.report.drop(chart, reason)
                    continue
                seen.add((chart.mode, chart.difficulty))
                entry["_customData"] = _accepted(custom, {"_difficultyLabel", *LEGACY}, self.report, chart.name)
                _colours(entry["_customData"], LEGACY, self.report, chart.name)
                index = entry.get("_environmentNameIdx")
                chart.environment = info.get("_environmentName")
                if type(index) is int and 0 <= index < len(names):
                    chart.environment = names[index]
                chart.data = {"load": (self.source, entry["_beatmapFilename"])}
                charts.append(chart)
        return charts

    def _collect_v4(self):
        info, charts, seen = self.info, [], set()
        info["customData"] = _accepted(info.get("customData", {}), INFO_FIELDS, self.report)
        for scheme in _objects(info.get("colorSchemes")):
            _colours(scheme, COLORS, self.report)
        names = info.get("environmentNames") or []
        legacy = {name[1:] for name in LEGACY}
        for entry in info["difficultyBeatmaps"]:
            chart = Chart(entry.get("characteristic"), entry.get("difficulty", ""), entry, {})
            custom = entry.get("customData") or {}
            reason = _playable(chart.mode, chart.difficulty) or _mods(chart, custom, self.report)
            if (chart.mode, chart.difficulty) in seen:
                reason = "listed twice"
            if reason:
                self.report.drop(chart, reason)
                continue
            seen.add((chart.mode, chart.difficulty))
            entry["customData"] = _accepted(custom, {"difficultyLabel", *legacy}, self.report, chart.name)
            _colours(entry["customData"], legacy, self.report, chart.name)
            index = entry.get("environmentNameIdx", 0)
            chart.environment = names[index] if type(index) is int and 0 <= index < len(names) else None
            chart.data = {"load": (self.source, entry["beatmapDataFilename"])}
            chart.light = {"load": (self.source, entry["lightshowDataFilename"])}
            charts.append(chart)
        return charts

    def _light_colours(self, entry):
        """The map's own right, left and white light colours, or None if it leaves them to the stage."""
        custom, index, schemes = entry["_customData"], entry.get("_beatmapColorSchemeIdx", -1), self.info.get("_colorSchemes")
        scheme = schemes[index] if isinstance(schemes, list) and type(index) is int and 0 <= index < len(schemes) else {}
        table = scheme.get("colorScheme") if isinstance(scheme, dict) and scheme.get("useOverride") is True else None
        table = table if isinstance(table, dict) else {}
        found = [custom.get(old, table.get(new)) for old, new in (
            ("_envColorRight", "environmentColor1"), ("_envColorLeft", "environmentColor0"), ("_envColorWhite", "environmentColorW"))]
        found[2] = found[2] or {"r": 1, "g": 1, "b": 1}
        return [[c["r"], c["g"], c["b"]] for c in found] if all(isinstance(c, dict) for c in found) else None

    def _redraw_lights(self, charts):
        """Replace Chroma lighting by ordinary light events, for every chart that shares its colours."""
        drawn = additive_chroma.redraw([chart.raw for chart in charts], self._light_colours(charts[0].entry))
        if drawn is None:
            return
        for chart, show in zip(charts, drawn.shows):
            chart.entry["_customData"].update(copy.deepcopy(drawn.palette))
            events = [e for e in show.events if 0 <= e[0] <= chart.last]
            boosts = [e for e in show.boosts if 0 <= e[0] <= chart.last]
            if "_events" in chart.data or "_version" in chart.data:
                names = ("_time", "_type", "_value", "_floatValue")
                kept = [e for e in _objects(chart.data.get("_events")) if e.get("_type") not in additive_chroma.LANES | {5}]
                kept += [dict(zip(names, e)) for e in events]
                kept += [{"_time": beat, "_type": 5, "_value": int(on)} for beat, on in boosts]
                chart.data["_events"] = sorted(kept, key=lambda e: e["_time"])
            else:
                kept = [e for e in _objects(chart.data.get("basicBeatmapEvents")) if e.get("et", 0) not in additive_chroma.LANES]
                kept += [dict(zip(("b", "et", "i", "f"), e)) for e in events]
                chart.data["basicBeatmapEvents"] = sorted(kept, key=lambda e: e.get("b", 0))
                chart.data["colorBoostBeatmapEvents"] = [{"b": beat, "o": on} for beat, on in boosts]
            self.report.add("chroma", chart.name, show.painted)
            self.report.rename("effects", chart.name, f"Chroma: {COSMETIC_MODS['Chroma']}", REDRAWN)

    def _share_colours(self):
        custom, index = ("customData", "beatmapColorSchemeIdx") if self.v4 else ("_customData", "_beatmapColorSchemeIdx")

        def colours(chart, value=None):
            block = chart.entry.setdefault(custom, {})
            names = [n for n in LEGACY for n in (n, n[1:])]
            if value is not None:
                for name in names:
                    block.pop(name, None)
                block.update(value[0])
                chart.entry.pop(index, None)
                if value[1] is not None:
                    chart.entry[index] = value[1]
            return {n: block[n] for n in names if n in block}, chart.entry.get(index)

        _shared_colours(self.charts, colours, self.report)

    def changes(self, charts):
        return self.report.lines({chart.name for chart in charts})

    def write(self, output, charts, audio=None):
        """Write one complete map folder. `audio` substitutes a decoded copy for quick probes."""
        output = Path(output)
        output.mkdir(parents=True)
        info = copy.deepcopy({k: v for k, v in self.info.items() if k not in ("_difficultyBeatmapSets", "difficultyBeatmaps")})
        song = info["audio"]["songFilename"] if self.v4 else info["_songFilename"]
        extra = [song, info.get("coverImageFilename" if self.v4 else "_coverImageFilename")]
        if self.v4:
            extra += [info["audio"]["audioDataFilename"], info.get("songPreviewFilename")]
        for name in {n for n in extra if n}:
            target = output / name
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(audio if audio and name == song else local_file(self.source, name), target)
        if self.stage:
            if self.v4:
                info["environmentNames"] = [self.stage]
            else:
                info["_environmentName"] = self.stage
                info.pop("_environmentNames", None)
        entries = []
        for number, chart in enumerate(charts):
            entry = copy.deepcopy(chart.entry)
            if self.stage or not self.v4:
                entry.pop("_environmentNameIdx", None)
                if self.v4:
                    entry["environmentNameIdx"] = 0
            name = f"chart-{number}.dat"
            entry["beatmapDataFilename" if self.v4 else "_beatmapFilename"] = name
            (output / name).write_bytes(canonical(chart.data))
            if self.v4:
                entry["lightshowDataFilename"] = f"light-{number}.dat"
                (output / entry["lightshowDataFilename"]).write_bytes(canonical(chart.light))
            entries.append((chart.mode, entry))
        if self.v4:
            info["difficultyBeatmaps"] = [entry for _, entry in entries]
        else:
            info["_difficultyBeatmapSets"] = [
                {"_beatmapCharacteristicName": mode, "_difficultyBeatmaps": [e for m, e in entries if m == mode]}
                for mode in dict.fromkeys(m for m, _ in entries)
            ]
        (output / "Info.dat").write_bytes(canonical(info))
        return output
