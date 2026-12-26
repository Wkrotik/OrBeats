"""Phone access: nothing without pairing, only companion routes afterwards, and off by default."""

import http.client
import json
import socket
import sys
from pathlib import Path

import pytest
from fastapi.testclient import TestClient

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "webapp"))
import phone_access
import server

HOST = "192.168.1.20:8766"
ORIGIN = {"Origin": f"http://{HOST}"}


@pytest.fixture
def access(tmp_path):
    result = phone_access.PhoneAccess(tmp_path / "phone-access.json")
    result._server, result._host = object(), HOST  # As if listening; no socket is opened.
    result.new_code()
    return result


@pytest.fixture
def phone(access):
    return TestClient(phone_access.PhoneGate(server.app, access), base_url=f"http://{HOST}")


def pair(client, access):
    response = client.post("/pair", json={"code": access.status()["code"]}, headers={**ORIGIN, "User-Agent": "Mozilla iPhone"})
    assert response.status_code == 200
    return response


def test_unpaired_phone_sees_only_the_pairing_page(phone):
    page = phone.get("/")
    assert page.status_code == 200 and "Pair this phone" in page.text and "companion.js" not in page.text
    assert "default-src 'none'" in page.headers["content-security-policy"]
    for path in ("/api/orbis/settings", "/api/install-queue", "/static/companion.js", "/openapi.json", "/api/orbis/phone"):
        assert phone.get(path).status_code == 401, path
    assert phone.post("/api/install-queue", json={"map_id": "1"}, headers=ORIGIN).status_code == 401


def test_code_is_single_use_and_wrong_or_foreign_attempts_fail(phone, access):
    code = access.status()["code"]
    assert phone.post("/pair", json={"code": code}).status_code == 403  # No origin.
    assert phone.post("/pair", json={"code": code}, headers={"Origin": "http://evil.test"}).status_code == 403
    assert phone.post("/pair", json={"code": "AAAA-AAAA"}, headers=ORIGIN).status_code == 403
    for body in (b"x" * 5000, b"[]", b"{}", b"nonsense"):
        assert phone.post("/pair", content=body, headers=ORIGIN).status_code == 400
    cookie = pair(phone, access).headers["set-cookie"]
    assert "HttpOnly" in cookie and "SameSite=strict" in cookie
    assert phone.post("/pair", json={"code": code}, headers=ORIGIN).status_code == 403


def test_guessing_and_waiting_end_the_code(access, monkeypatch):
    code = access.status()["code"]
    for _ in range(phone_access.CODE_ATTEMPTS):
        assert access.pair("AAAA-AAAA") is None
    assert access.pair(code) is None and access.status()["code"] == ""
    access.new_code()
    code, now = access.status()["code"], phone_access.time.monotonic()
    monkeypatch.setattr(phone_access.time, "monotonic", lambda: now + phone_access.CODE_SECONDS + 1)
    assert access.pair(code) is None and access.status()["qr"] == ""


def test_paired_phone_reaches_the_companion_and_nothing_else(phone, access):
    pair(phone, access)
    assert "companion.js" in phone.get("/").text
    for path in ("/static/companion.js", "/static/companion.webmanifest", "/static/orbeats-192.png", "/api/install-queue"):
        assert phone.get(path).status_code == 200, path
    for path in ("/api/orbis/phone", "/api/orbis/%70hone", "/api/backups", "/api/config", "/openapi.json", "/docs",
                 "/static/app.js", "/%3F/api/backups", "/api/jobs"):
        assert phone.get(path).status_code == 404, path
    assert phone.post("/api/orbis/phone/enable", headers=ORIGIN).status_code == 404
    assert phone.post("/api/install-queue/clear").status_code == 403
    assert phone.post("/api/install-queue/clear", headers={"Origin": "http://evil.test"}).status_code == 403
    assert phone.post("/api/install-queue/clear", headers=ORIGIN).status_code == 200


def test_another_host_name_is_refused_even_when_paired(phone, access):
    pair(phone, access)
    assert phone.get("/", headers={"Host": "evil.test"}).status_code == 403


def test_the_gate_judges_the_same_path_that_the_router_dispatches(phone, access):
    pair(phone, access)
    # An encoded "?" ends the path of a rebuilt URL, but not the path the router matches.
    assert phone.get("/api/install-queue%3Fx").status_code == 404
    assert phone.get("/%3Fx").status_code == 404


def test_signing_out_and_expiry_apply_immediately(phone, access, monkeypatch):
    pair(phone, access)
    (paired,) = access.status()["phones"]
    assert paired["name"] == "iPhone" and "hash" not in paired
    access.forget(paired["id"])
    assert phone.get("/api/install-queue").status_code == 401
    access.new_code()
    pair(phone, access)
    now = phone_access.time.time()
    monkeypatch.setattr(phone_access.time, "time", lambda: now + phone_access.SESSION_SECONDS + 1)
    assert phone.get("/api/install-queue").status_code == 401


def test_only_hashes_are_saved_and_a_damaged_file_means_off(access, tmp_path):
    token = access.pair(access.status()["code"])
    saved = (tmp_path / "phone-access.json").read_text()
    assert token not in saved
    assert phone_access.PhoneAccess(tmp_path / "phone-access.json").recognises(token)
    (tmp_path / "phone-access.json").write_text('{"enabled": true, "phones": 3}')
    damaged = phone_access.PhoneAccess(tmp_path / "phone-access.json")
    assert not damaged.recognises(token) and not damaged._saved["enabled"]


def test_phone_cannot_point_the_computer_at_local_files(phone, access):
    pair(phone, access)
    assert phone.get("/api/orbis/settings").json()["phone"] is True
    response = phone.post("/api/orbis/settings", json={"ip": "192.0.2.1", "template": "/etc/passwd"}, headers=ORIGIN)
    assert response.status_code == 403


def test_a_client_header_cannot_claim_to_be_the_gate():
    response = TestClient(server.app, base_url="http://127.0.0.1").get("/api/orbis/phone", headers={"orbeats.phone": "1"})
    assert response.status_code == 200 and response.json()["enabled"] is False


def test_listener_is_private_opt_in_and_really_closes(tmp_path, monkeypatch):
    access = phone_access.PhoneAccess(tmp_path / "phone-access.json")
    access.resume(server.app)
    assert not access.status()["enabled"]  # Never opened unless it was turned on.
    monkeypatch.setattr(phone_access, "local_address", lambda console="": "127.0.0.1")
    with socket.socket() as taken:  # A busy port falls back to a free one.
        taken.bind(("127.0.0.1", 0))
        taken.listen()
        access._saved["port"] = taken.getsockname()[1]
        access.enable(server.app)
        host = access.host
        assert host != "127.0.0.1:%d" % taken.getsockname()[1]
    try:
        access.enable(server.app)  # Repeating it keeps the listener and only renews the code.
        assert access.host == host
        connection = http.client.HTTPConnection(host, timeout=10)
        connection.request("GET", "/")
        assert b"Pair this phone" in connection.getresponse().read()
        connection.close()
        assert json.loads((tmp_path / "phone-access.json").read_text())["enabled"] is True
    finally:
        access.disable()
    with pytest.raises(OSError):
        socket.create_connection(host.split(":"), timeout=2).close()
    assert json.loads((tmp_path / "phone-access.json").read_text())["enabled"] is False


def test_public_and_loopback_addresses_are_never_used(monkeypatch):
    class Probe:
        def __init__(self, *args): pass
        def __enter__(self): return self
        def __exit__(self, *args): return False
        def connect(self, target): pass
        def getsockname(self): return (self.address, 0)

    monkeypatch.setattr(phone_access.socket, "socket", Probe)
    for address in ("203.0.113.7", "8.8.8.8", "127.0.0.1", "169.254.3.4"):
        Probe.address = address
        if address == "203.0.113.7":
            continue  # Documentation range counts as private; it is never routed.
        with pytest.raises(ValueError, match="No private network"):
            phone_access.local_address("192.0.2.1")
    Probe.address = "10.0.0.5"
    assert phone_access.local_address("192.0.2.1") == "10.0.0.5"
