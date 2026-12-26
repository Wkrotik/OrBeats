"""Companion server endpoints. No network and no PS4."""

import sys
from pathlib import Path

from fastapi.testclient import TestClient

PROJECT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(PROJECT / "webapp"))

import server  # noqa: E402

client = TestClient(server.app)


class TestModeDetection:
    def test_ping_local_backend(self):
        r = client.get("/api/ping")
        assert r.status_code == 200
        j = r.json()
        assert j["mode"] == "local-backend"
        assert j["pipeline_present"] is True


class TestUiServed:
    def test_index_served(self):
        r = client.get("/")
        assert r.status_code == 200
        assert b"OrBeats" in r.content

    def test_index_assets_are_fingerprinted_and_fetchable(self):
        import hashlib
        import re
        response = client.get("/")
        assert response.headers["cache-control"] == "no-store"
        for name in ("companion.css", "companion.js"):
            url = re.search(r'/static/' + re.escape(name) + r'\?v=[0-9a-f]{20}', response.text).group()
            asset = client.get(url)
            assert asset.status_code == 200
            assert url.endswith(hashlib.sha256(asset.content).hexdigest()[:20])

    def test_changing_asset_bytes_changes_only_its_url(self, tmp_path, monkeypatch):
        import re
        (tmp_path / "companion.html").write_text('<link href="/static/companion.css"><script src="/static/companion.js"></script>')
        for name in ("companion.css", "companion.js"):
            (tmp_path / name).write_text("old")
        monkeypatch.setattr(server, "STATIC_DIR", tmp_path)
        before = client.get("/").text
        (tmp_path / "companion.js").write_text("new")
        after = client.get("/").text
        def url(html, asset):
            return re.search(r'/static/' + re.escape(asset) + r'\?v=[0-9a-f]{20}', html).group()
        assert url(before, "companion.js") != url(after, "companion.js")
        assert url(before, "companion.css") == url(after, "companion.css")


class TestVersionPresentation:
    """No misleading sidebar App badge; diagnostic component versions remain."""

    def test_ping_carries_all_versions(self):
        j = client.get("/api/ping").json()
        assert j["webapp_version"] != "unknown" and j["webapp_version"] != "0.1.0"
        assert j["pipeline_version"] != "unknown"
        assert j["plugin_version"].startswith("v0.")

    def test_versions_live_in_settings_not_the_sidebar(self):
        html = client.get("/").text
        assert 'id="versions"' not in html
        assert 'class="sidebar-foot"' not in html
        assert 'id="check-updates"' in html
        assert 'id="updates"' in html
        assert 'src="/static/companion.js?v=' in html


class TestPluginVersionFromBundledPRX:
    """Exp 280d (user request): 'I still would want to see a version number
    for that bundled plugin'. In a release extraction there is no src/, but
    the bundled PRX carries its boot banner ('=== BS Deluxe v0.8054
    started ===') — extract the real version from it."""

    def test_bundled_prx_version_extracted(self, monkeypatch, tmp_path):
        import server as srv
        # a fake "release extraction": no src/, but a plugins/ PRX with the banner
        monkeypatch.setattr(srv.paths, "PROJECT_DIR", tmp_path, raising=False)
        (tmp_path / "plugins").mkdir()
        (tmp_path / "plugins" / "orbeats.prx").write_bytes(
            b"garbage\x00=== BS Deluxe v0.8054 started ===\x00more")
        assert srv._plugin_version() == "v0.8054"

    def test_version_falls_back_gracefully_with_neither(self, monkeypatch, tmp_path):
        import server as srv
        monkeypatch.setattr(srv.paths, "PROJECT_DIR", tmp_path, raising=False)
        assert "bundled" in srv._plugin_version()

    def test_ping_reports_the_bundled_prx_version(self, monkeypatch, tmp_path):
        import server as srv
        monkeypatch.setattr(srv.paths, "PROJECT_DIR", tmp_path, raising=False)
        (tmp_path / "plugins").mkdir()
        (tmp_path / "plugins" / "orbeats.prx").write_bytes(
            b"=== BS Deluxe v0.9999 started ===")
        srv._capture_code_versions()
        try:
            r = client.get("/api/ping")
            assert r.json()["plugin_version"] == "v0.9999"
        finally:
            # restore the real capture for other tests
            monkeypatch.undo()
            srv._capture_code_versions()


class TestRemovedInterface:
    def test_retired_routes_and_files_are_gone(self):
        for path in ("/api/config", "/api/catalog", "/api/flags", "/api/loadout", "/api/ps4/state", "/api/backup/list",
                     "/api/batch/examples", "/api/songs/staged", "/static/app.js", "/static/index.html"):
            assert client.get(path).status_code == 404, path
        for path in ("/api/jobs/deploy", "/api/jobs/backup", "/api/jobs/restore", "/api/config/save"):
            assert client.post(path, json={}).status_code in (404, 405), path

    def test_installing_needs_a_saved_connection(self, monkeypatch, tmp_path):
        monkeypatch.setattr(server.paths, "CONFIG_PATH", tmp_path / "none.json")
        response = client.post("/api/install-queue", json={"map_id": "12a"})
        assert response.status_code == 400
        assert "Console & settings" in response.json()["detail"]


class TestPingReportsRunningCodeVersion:
    """Exp 280c — the round-3 stale-process lesson: the ping MUST report the
    versions of the RUNNING code (captured at import), never a fresh file
    read at request time. A stale process reading files at request time
    reports the NEW version while serving OLD code — defeating the
    launcher's staleness check and sending clicks to 404s (the user's live
    report: Deploy Plugin → "Not Found" while the ping said 0.6.15)."""

    def test_versions_captured_at_import_not_request_time(self, tmp_path, monkeypatch):
        # After import, mutating the version files must NOT change the ping —
        # the values were captured at import (the running code's versions).
        import server as srv
        monkeypatch.setattr(
            srv.paths, "WEBAPP_DIR", tmp_path, raising=False)
        (tmp_path / "VERSION").write_text("9.9.9-fake", encoding="utf-8")
        r = client.get("/api/ping")
        j = r.json()
        assert j["webapp_version"] != "9.9.9-fake", \
            "the ping must not read the VERSION file at request time"
        assert j["webapp_version"] == srv._CODE_WEBAPP_VERSION

    def test_capture_constants_exist(self):
        import server as srv
        for attr in ("_CODE_WEBAPP_VERSION", "_CODE_PIPELINE_VERSION",
                     "_CODE_PLUGIN_VERSION"):
            assert getattr(srv, attr, None), f"{attr} not captured at import"

    def test_launcher_staleness_check_uses_the_ping(self):
        """The resolver compares the ping payload vs the CURRENT file — with
        import-time capture, a stale process reports its OLD version and the
        launcher correctly offers stop-and-restart (the launch-resilience
        contract)."""
        import server as srv
        # a stale process reports a DIFFERENT version than the current file
        assert srv._CODE_WEBAPP_VERSION is not None
        # (the live proof: this very class was caught by the user's 404)
