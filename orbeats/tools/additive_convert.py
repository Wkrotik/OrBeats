"""Offline conversion of one map folder. No console, configuration or network access.

Installation and the public compatibility check both call convert(), so an answer shown
before installing cannot disagree with the importer that later performs the installation.

A map that cannot be converted 1:1 is never changed silently. convert() raises NeedsApproval
with the exact list of changes; passing its approval code back applies those changes and no
others. A different map version or converter result needs a new approval.
"""

from __future__ import annotations

import hashlib
import json
import subprocess
import wave
from dataclasses import dataclass, field, replace
from pathlib import Path

import import_v3_additive
import import_v4_additive
import prepare_additive_bundle


class NeedsApproval(ValueError):
    """The map is only installable with changes that nobody has agreed to yet."""

    def __init__(self, changes, approval):
        self.changes, self.approval = changes, approval
        super().__init__("This map can't be converted 1:1. Approve these changes first: " + "; ".join(changes))


@dataclass(frozen=True)
class Converted:
    source: Path  # InfoV2-shaped folder that the media and bundle steps read
    folder: Path  # normalized charts plus decoded audio, already reloaded and validated
    report: dict
    notices: list[str] = field(default_factory=list)
    changes: list[str] = field(default_factory=list)
    approval: str = ""


def read_info(source):
    infos = [p for p in Path(source).iterdir() if p.name.lower() == "info.dat"]
    if len(infos) != 1:
        raise ValueError("one Info.dat required")
    info = json.loads(infos[0].read_text(encoding="utf-8-sig"))
    if not isinstance(info, dict):
        raise ValueError("Info.dat must contain an object")
    return info


def _notices(report):
    for difficulty, count in report.get("ignored_v2_wall_placeholders", {}).items():
        yield f"Ignored {count} all-zero legacy wall placeholders in {difficulty}; playable walls retained."
    for difficulty, speed in report.get("default_njs", {}).items():
        yield f"Using native default note jump speed: {difficulty} {speed}."
    for skipped in report.get("skipped_difficulties", []):
        yield "Not installed: " + skipped


def exact(source, work, log=lambda message: None):
    """Convert 1:1 into new folders below `work`, or raise ValueError saying why that is impossible."""
    source, work = Path(source).resolve(), Path(work)
    try:
        if not str(read_info(source).get("_version", "")).startswith("2."):
            log("Converting supported InfoV4/V4 charts to the PS4 format...")
            normalized = work / "v4-source"
            import_v4_additive.normalize(source, normalized, prepare_additive_bundle.local_file)
            source = normalized
        log("Validating and converting map/audio...")
        report = import_v3_additive.import_song(source, work / "normalized")
    except (KeyError, TypeError, AttributeError, IndexError) as exc:
        detail = f"missing {exc}" if isinstance(exc, KeyError) else str(exc)
        raise ValueError("malformed map data: " + detail[:300]) from exc
    except (subprocess.CalledProcessError, subprocess.TimeoutExpired) as exc:
        raise ValueError("map audio could not be decoded") from exc
    return Converted(source, work / "normalized", report, list(_notices(report)))


def _reason(exc):
    """Drop the importer's own difficulty prefix; the caller names the difficulty."""
    text = str(exc)
    if text.startswith("No playable Standard difficulties"):
        return "it only contains lights"
    return (text.split("): ", 1)[1] if ".dat): " in text else text)[:300]


def _adapted(source, work, log):
    """Apply every permitted change, then require the strict importer to accept the result."""
    from additive_adapt import Adapted

    log("Not convertible 1:1; checking which parts would have to change...")
    info = read_info(source)
    song = info["_songFilename"] if "_songFilename" in info else info["audio"]["songFilename"]
    decoded = work / "decoded.wav"
    import_v3_additive.decode_audio("ffmpeg", prepare_additive_bundle.local_file(source, song), decoded)
    with wave.open(str(decoded)) as audio:
        plan = Adapted(source, audio.getnframes() / audio.getframerate())
    charts = plan.charts
    for attempt in range(2):
        if not charts:
            raise ValueError("No difficulty can be installed. " + "; ".join(plan.report.refusals()))
        try:
            room = work / f"adapted-{attempt}"
            result = exact(plan.write(room / "map", charts), room)
            return replace(result, changes=plan.changes(charts))
        except ValueError as exc:
            if attempt:
                raise
            problem = exc
        # Find the difficulties that the strict importer still refuses, and say why.
        kept = []
        for number, chart in enumerate(charts):
            room = work / f"probe-{number}"
            try:
                exact(plan.write(room / "map", [chart], audio=decoded), room)
                kept.append(chart)
            except ValueError as exc:
                plan.report.drop(chart, _reason(exc))
        if kept == charts:
            raise problem
        charts = kept


def convert(source, work, log=lambda message: None, approval=""):
    """Convert into new folders below `work`; the source folder is never modified.

    ValueError means this map cannot be converted, and its subclass NeedsApproval that it can be
    with changes. Host problems, such as a missing FFmpeg, keep their own exception type so they
    are never reported as a map being incompatible.
    """
    source, work = Path(source).resolve(), Path(work)
    try:
        result = exact(source, work, log)
    except ValueError as problem:
        try:
            result = _adapted(source, work, log)
        except (KeyError, TypeError, AttributeError, IndexError, StopIteration, subprocess.SubprocessError):
            raise problem from None  # Malformed beyond the adapter: the first reason is the useful one.
        if not result.changes:
            raise problem
        code = _approval(source, result.changes)
        if approval != code:
            raise NeedsApproval(result.changes, code) from problem
        result = replace(result, approval=code)
        for change in result.changes:
            log("Approved change: " + change)
    for notice in result.notices:
        log(notice)
    return result


def _approval(source, changes):
    """Bind an approval to these exact map files and this exact list of changes."""
    info = next(p for p in source.iterdir() if p.name.lower() == "info.dat").read_bytes()
    digest = hashlib.sha256(info)
    for name in import_v4_additive.references(json.loads(info.decode("utf-8-sig"))):
        digest.update(prepare_additive_bundle.local_file(source, name).read_bytes())
    digest.update(json.dumps(changes).encode())
    return digest.hexdigest()[:24]
