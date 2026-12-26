"""One reviewed policy for custom metadata, shared by the InfoV2, InfoV4 and chart importers.

Editors write the same descriptive blocks into every Info version, with or without a
leading underscore. Keeping a separate allowlist per importer meant each new editor label
broke imports in whichever list had not been updated yet, so every field is declared once.

Three outcomes only:
- a known descriptive field is validated and has no effect on the converted song;
- a declared mod dependency refuses and names the dependency;
- anything unknown refuses and names the field. Never infer that it is harmless.
"""

import math

MAX_TEXT = 10000
# Beatmapper records editor-only colour previews here; authored colours live per difficulty.
COSMETIC_EDITOR_MODS = {"customColors"}


def _refuse(key, detail=""):
    raise ValueError("unsupported requirements/custom metadata: " + key + detail)


def _any(key, value):
    """Credits/colours whose shape is irrelevant here or validated by the palette importer."""


def _text(key, value):
    if not isinstance(value, str) or len(value) > MAX_TEXT:
        raise ValueError("invalid descriptive text metadata: " + key)


def _provenance(key, value):
    if not isinstance(value, dict):
        raise ValueError("invalid editor provenance metadata: " + key)


def _messages(key, value):
    """SongCore display text. Unlike requirements/suggestions it never names a dependency."""
    if not isinstance(value, list) or len(value) > 1000:
        raise ValueError("invalid descriptive message list: " + key)
    for item in value:
        _text(key, item)


def _editor_settings(key, value):
    _provenance(key, value)
    for editor in value.values():
        mods = editor.get("modSettings", {}) if isinstance(editor, dict) else {}
        _enabled_mods(key, mods)
    _enabled_mods(key, value.get("modSettings", {}))


def _enabled_mods(key, mods):
    if not isinstance(mods, dict):
        raise ValueError("invalid editor provenance metadata: " + key)
    enabled = sorted(
        name for name, setting in mods.items()
        if name not in COSMETIC_EDITOR_MODS and (setting.get("isEnabled") if isinstance(setting, dict) else setting)
    )
    if enabled:
        _refuse(key, "; mod-dependent maps are not supported (" + ", ".join(n[:80] for n in enabled[:4])
                + "); no effects were stripped")


def _icons(key, value):
    """SongCore labels/icons for a characteristic. PS4 uses its own; charts are unaffected."""
    fields = {"characteristic", "label", "iconPath"}
    if not isinstance(value, list) or len(value) > 100 or any(
        not isinstance(row, dict) or set(row) - fields or any(not isinstance(v, str) for v in row.values())
        for row in value
    ):
        raise ValueError("invalid characteristic display metadata: " + key)


def _timing(key, value):
    if type(value) not in (int, float) or not math.isfinite(value) or not 0 <= value <= 100000:
        raise ValueError("invalid descriptive timing annotation: " + key)


def _dependency(key, value):
    if value == []:
        return
    detail = ""
    if isinstance(value, list):
        detail = ("; mod-dependent maps are not supported (" + ", ".join(str(v)[:80] for v in value[:4])
                  + "); no effects were stripped")
    _refuse(key, detail)


def _empty_text(key, value):
    if value != "":
        _refuse(key)


def _offset(key, value):
    if type(value) not in (int, float) or not math.isfinite(value):
        _refuse(key)


# Accepted at any level: empty mod declarations and editor cursor offsets.
COMMON = {
    "requirements": _dependency,
    "suggestions": _dependency,
    "warnings": _messages,
    "information": _messages,
    "customEnvironment": _empty_text,
    "customEnvironmentHash": _empty_text,
    "editorOffset": _offset,
    "editorOldOffset": _offset,
}
# Accepted only where an importer names them, never as a blanket permission.
DECLARED = {
    "editors": _provenance,
    "editor": _text,
    "editorSettings": _editor_settings,
    "contributors": _any,
    "songMetadata": _provenance,
    "description": _text,
    "automapper": _text,
    "beatSage": _provenance,
    "characteristicData": _icons,
    "firstNoteBeat": _timing,
    "introPadSeconds": _timing,
}


def _spellings(names):
    return frozenset(prefix + name for name in names for prefix in ("", "_"))


INFO_FIELDS = _spellings(DECLARED)


def check(custom, allowed=frozenset()):
    """Validate one customData object; `allowed` lists the descriptive keys of that location."""
    if not isinstance(custom, dict):
        raise ValueError("unsupported requirements/custom metadata")
    for key, value in custom.items():
        name = key.removeprefix("_")
        if name in COMMON:
            COMMON[name](key, value)
        elif key in allowed:
            DECLARED.get(name, _any)(key, value)
        else:
            _refuse(key)


def without_inert_indices(chart):
    """Drop misplaced chart-level editor defaults; never discard a real selection."""
    keys = ("_beatmapColorSchemeIdx", "_environmentNameIdx")
    for key in keys:
        if key in chart and (type(chart[key]) is not int or chart[key] != 0):
            raise ValueError("unsupported chart-level presentation index: " + key)
    return {key: value for key, value in chart.items() if key not in keys}


PLAYABLE = ("colorNotes", "bombNotes", "obstacles", "sliders", "burstSliders", "arcs", "chains")


def playable(chart):
    """Whether a V3/V4 chart holds anything to play; empty editor placeholders do not."""
    return any(chart.get(key) for key in PLAYABLE)
