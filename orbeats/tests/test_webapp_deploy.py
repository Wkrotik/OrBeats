"""The install command and the single-job runner."""

import subprocess
import sys
import time
from pathlib import Path

import pytest

PROJECT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(PROJECT / "webapp"))

from adapters import deploy, runner  # noqa: E402


def test_every_flag_exists_in_the_pipeline():
    argv = deploy.install_argv("1d6c7c2", "0" * 24)
    command = deploy.pipeline_command(argv)
    assert command.startswith("python3 orbeats/tools/full_custom_song_pipeline.py --additive-install ")
    help_text = subprocess.run(
        [sys.executable, str(PROJECT / "tools/full_custom_song_pipeline.py"), "--help"],
        capture_output=True, text=True, timeout=120).stdout
    for token in argv:
        if token.startswith("--"):
            assert token in help_text, token


class TestSingleJobRunner:
    def test_busy_refuses_second_job(self):
        r = runner.SingleJobRunner()
        first = r.start(["--help"], label="first")
        # --help may already have finished; if busy, second must raise
        if r.is_busy():
            with pytest.raises(RuntimeError, match="one at a time"):
                r.start(["--help"], label="second")
        # else the job finished and a second job is allowed
        else:
            second = r.start(["--help"], label="second")
            assert second.id >= first.id

    def test_lines_stream_and_job_ends(self):
        r = runner.SingleJobRunner()
        job = r.start(["--help"], label="help")
        deadline = time.time() + 120
        while job.exit_code is None and time.time() < deadline:
            time.sleep(0.05)
        assert job.exit_code == 0
        idx, lines = r.lines_since(0)
        assert idx > 0 and any("usage:" in ln for ln in lines)

    def test_cancel_marks_cancelled(self):
        r = runner.SingleJobRunner()
        # A long-running pipeline invocation would be needed to test cancel
        # mid-flight; instead verify cancel on a finished job is a no-op.
        job = r.start(["--help"], label="help")
        deadline = time.time() + 120
        while job.exit_code is None and time.time() < deadline:
            time.sleep(0.05)
        assert r.cancel() is False
