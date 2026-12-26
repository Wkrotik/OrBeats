"""The pipeline command that installs one map."""

from __future__ import annotations

from pathlib import Path

from . import paths


def install_argv(map_id: str, approval: str = "") -> list[str]:
    """Pipeline arguments for a BeatSaver map; approval is the code of an agreed change list."""
    if not map_id:
        raise ValueError("Choose a BeatSaver map first.")
    agreed = ["--approve-changes", approval] if approval else []
    return ["--additive-install", "--download-beat-saver-song", map_id, *agreed,
            "--config", str(paths.CONFIG_PATH)]


def pipeline_command(argv: list[str]) -> str:
    """The command as shown in the log."""
    script = Path(paths.PIPELINE)
    if script.is_relative_to(paths.RELEASE_ROOT):
        script = script.relative_to(paths.RELEASE_ROOT)
    return f"python3 {script} {' '.join(argv)}"
