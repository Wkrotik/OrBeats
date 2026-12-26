#!/usr/bin/env python3
"""Local companion server: serves the interface and runs one installation at a time.

Every console change happens in a pipeline subprocess (adapters/runner.py).

    python3 webapp/server.py            # binds 127.0.0.1:8765, opens the browser
    python3 webapp/server.py --no-browser --port 9000
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import threading
from pathlib import Path

from adapters import install_queue, paths, runner
from fastapi import FastAPI, HTTPException
from fastapi.responses import HTMLResponse
from fastapi.staticfiles import StaticFiles

app = FastAPI(title="OrBeats")
from companion_api import router as companion_router
import phone_access
import first_setup
app.include_router(phone_access.router)  # Before the companion's own /api/orbis routes.
app.include_router(companion_router)
from starlette.middleware.trustedhost import TrustedHostMiddleware
from fastapi.responses import JSONResponse
app.add_middleware(TrustedHostMiddleware, allowed_hosts=['localhost','127.0.0.1','[::1]','testserver'])
@app.middleware("http")
async def local_origin_guard(request, call_next):
    origin=request.headers.get('origin')
    if request.method not in ('GET','HEAD','OPTIONS') and origin:
        from urllib.parse import urlsplit
        parsed=urlsplit(origin)
        if parsed.scheme not in ('http','https') or parsed.netloc!=request.headers.get('host'):
            return JSONResponse({'detail':'Cross-origin console changes are refused'},status_code=403)
    if request.method in ('POST', 'DELETE', 'PUT', 'PATCH'):
        path = request.url.path
        management = (path in ('/api/orbis/settings', '/api/orbis/plugin', '/api/orbis/extras')
                      or path.startswith('/api/orbis/library/')
                      or path.startswith('/api/orbis/setup/')
                      or path.startswith('/api/orbis/recovery/')
                      or path.startswith('/api/orbis/updates/'))
        if first_setup.activity()['busy'] and (management or path == '/api/install-queue/start'):
            return JSONResponse({'detail': 'First setup is working. Follow its progress before starting another operation.'}, status_code=409)
        if management and (RUNNER.is_busy() or INSTALL_QUEUE.has_work()):
            detail = ('A job is already running. Wait before starting another operation.'
                      if RUNNER.is_busy() and not INSTALL_QUEUE.has_work()
                      else 'Finish or clear the installation queue before changing the connection, plugin or library.')
            return JSONResponse({'detail': detail}, status_code=409)
    return await call_next(request)

RUNNER = runner.SingleJobRunner()
INSTALL_QUEUE = install_queue.InstallQueue(RUNNER)
STATIC_DIR = paths.WEBAPP_DIR / "static"


# --------------------------------------------------------------------------
# Running version + interface
# --------------------------------------------------------------------------
# Code-version capture (Exp 280c — the round-3 stale-process lesson):
# the ping MUST report the versions of the RUNNING CODE, captured at import,
# NOT a fresh file read at request time. A stale server process (started before
# a pull) reading the files at request time reports the NEW version while
# serving OLD code — defeating the launcher's staleness check ("current" →
# reuse) and sending the user's clicks to 404s (the user's live report:
# Deploy Plugin → "❌ Not Found" while the ping proudly said 0.6.15).
_CODE_WEBAPP_VERSION = None
_CODE_PIPELINE_VERSION = None
_CODE_PLUGIN_VERSION = None


def _capture_code_versions():
    """Capture once at import: these are the versions THIS process runs."""
    global _CODE_WEBAPP_VERSION, _CODE_PIPELINE_VERSION, _CODE_PLUGIN_VERSION
    _CODE_WEBAPP_VERSION = _webapp_version()
    _CODE_PIPELINE_VERSION = _pipeline_version()
    _CODE_PLUGIN_VERSION = _plugin_version()


@app.get("/api/ping")
def ping():
    """Identify a running companion to the launcher, with the versions captured at import."""
    return {"mode": "local-backend",
            "webapp_version": _CODE_WEBAPP_VERSION or _webapp_version(),
            "pipeline_version": _CODE_PIPELINE_VERSION or _pipeline_version(),
            "plugin_version": _CODE_PLUGIN_VERSION or _plugin_version(),
            "pipeline_present": paths.PIPELINE.exists()}


def _webapp_version() -> str:
    v = paths.WEBAPP_DIR / "VERSION"
    try:
        return v.read_text(encoding="utf-8").strip() or "unknown"
    except OSError:
        return "unknown"


def _pipeline_version() -> str:
    v = paths.PROJECT_DIR / "VERSION"
    try:
        return v.read_text(encoding="utf-8").strip() or "unknown"
    except OSError:
        return "unknown"


def _plugin_version() -> str:
    """Parse #define PLUGIN_VERSION from the plugin source; in a release
    extraction (no src/), read the version out of the BUNDLED PRX instead —
    the binary carries its boot-banner string ('=== OrBeats v0.8054
    started ==='), so release users still see a real version number (user
    request, Exp 280d — 'bundled' told them nothing)."""
    src = paths.PROJECT_DIR / "src" / "main.cpp"
    try:
        for line in src.read_text(encoding="utf-8").splitlines():
            if "PLUGIN_VERSION" in line and '"' in line:
                return line.split('"')[1]
    except OSError:
        pass
    prx = paths.PROJECT_DIR / "plugins" / "orbeats.prx"
    try:
        import re
        m = re.search(rb"(?:OrBeats|BS Deluxe) v(\d+\.\d+) started",
                      prx.read_bytes())
        if m:
            return "v" + m.group(1).decode()
    except OSError:
        pass
    return "bundled (no version found)"


# Capture at import (Exp 280c): after the last version-reader definition.
_capture_code_versions()


@app.get("/")
def index():
    # A fresh shell alone is insufficient: cached JS/CSS can still predate its
    # controls. Change each asset URL whenever its bytes change, independent of
    # timestamps/version bumps, while retaining ordinary static-file caching.
    html = (STATIC_DIR / "companion.html").read_text(encoding="utf-8")
    for asset in ("companion.css", "companion.js"):
        digest = hashlib.sha256((STATIC_DIR / asset).read_bytes()).hexdigest()[:20]
        html = html.replace(f'/static/{asset}"', f'/static/{asset}?v={digest}"')
    return HTMLResponse(html, headers={"Cache-Control": "no-store"})


# --------------------------------------------------------------------------
# Installation queue and its job log
# --------------------------------------------------------------------------
def _require_config() -> None:
    """Installing needs a saved connection."""
    if not paths.CONFIG_PATH.exists():
        raise HTTPException(400, "Save the PS4 address in Console & settings first.")


@app.post("/api/jobs/cancel")
def jobs_cancel():
    INSTALL_QUEUE.pause()
    return {"ok": RUNNER.cancel()}


@app.get("/api/install-queue")
def queue_status():
    return INSTALL_QUEUE.status()


@app.post("/api/install-queue")
def queue_add(body: dict):
    _require_config()
    try:
        return INSTALL_QUEUE.add(body.get("map_id", ""), body.get("title", ""),
                                 body.get("approval", ""), body.get("changes"))
    except ValueError as exc:
        raise HTTPException(400, str(exc)) from exc


@app.post("/api/install-queue/{action}")
def queue_action(action: str):
    try:
        if action == "start":
            extraction = first_setup.pending()
            if extraction and not extraction["restored"]:
                raise ValueError("Finish First setup: close Beat Saber and restore extraction settings before starting installations")
            _require_config()
            INSTALL_QUEUE.start()
        elif action == "pause":
            INSTALL_QUEUE.pause()
        elif action == "clear":
            INSTALL_QUEUE.clear()
        else:
            raise HTTPException(404, "Unknown queue action")
    except ValueError as exc:
        raise HTTPException(400, str(exc)) from exc
    return INSTALL_QUEUE.status()


@app.delete("/api/install-queue/{entry_id}")
def queue_remove(entry_id: str):
    try:
        INSTALL_QUEUE.remove(entry_id)
    except ValueError as exc:
        raise HTTPException(409, str(exc)) from exc
    return INSTALL_QUEUE.status()


@app.get("/api/jobs/lines")
def jobs_lines(after: int = 0, job_id: str | None = None):
    """Legacy cursor contract; job-aware clients also handle queue transitions."""
    if job_id is not None:
        return RUNNER.snapshot(after, job_id)
    index, lines = RUNNER.lines_since(after)
    return {"index": index, "lines": lines, **RUNNER.status()}


# Static assets (must be mounted LAST so /api routes win)
if Path(STATIC_DIR).exists():
    app.mount("/static", StaticFiles(directory=str(STATIC_DIR)), name="static")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[1])
    parser.add_argument("--port", type=int, default=8765)
    parser.add_argument("--host", default="127.0.0.1",
                        help="local only by default — do not expose the PS4's "
                             "FTP credentials on the network")
    parser.add_argument("--no-browser", action="store_true",
                        help="don't auto-open the browser on start")
    parser.add_argument("--restore-queue", type=Path,
                        help="Restore an explicitly saved idle queue; stays paused until manual start")
    args = parser.parse_args()
    if args.restore_queue:
        if args.restore_queue.stat().st_size > 2000000:
            parser.error("Queue snapshot exceeds size bound")
        INSTALL_QUEUE.restore(json.loads(args.restore_queue.read_text()))

    port = _resolve_launch_port(args.host, args.port, open_browser=not args.no_browser)

    print(f"OrBeats web app — http://{args.host}:{port}")
    print(f"  release root: {paths.RELEASE_ROOT}")
    print(f"  pipeline:     {paths.find_pipeline()}")
    if not args.no_browser:
        import webbrowser
        threading.Timer(1.0, lambda: webbrowser.open(
            f"http://{args.host}:{port}")).start()
    import uvicorn
    phone_access.ACCESS.resume(app, phone_access.console_address())
    uvicorn.run(app, host=args.host, port=port, log_level="warning")


# ── Resilient launch (Exp 278h, user directives) ──────────────────────
# When the preferred port is busy, IDENTIFY the occupant and PRESENT OPTIONS
# instead of dying with uvicorn's raw "[Errno 98] address already in use".
# Non-interactive contexts (stdin not a TTY / EOF) take the smart default with
# a printed notice. EVERY error message carries a suggested course of action.
def _port_in_use(host: str, port: int) -> bool:
    """True when something is already listening on host:port (TCP connect probe)."""
    import socket
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as s:
        s.settimeout(0.4)
        return s.connect_ex((host, port)) == 0


def _who_is_on(host: str, port: int) -> tuple[str | None, dict | None]:
    """Identify a OrBeats web app instance already on the port.
    Returns (human description, ping payload) — (None, None) when the listener
    is not one of ours (or unreachable)."""
    try:
        import urllib.request
        with urllib.request.urlopen(f"http://{host}:{port}/api/ping", timeout=1.5) as r:
            payload = json.loads(r.read())
        if isinstance(payload, dict) and payload.get("mode") == "local-backend":
            desc = (f"OrBeats web app {payload.get('webapp_version', '?')} "
                    f"(pipeline {payload.get('pipeline_version', '?')}, "
                    f"plugin {payload.get('plugin_version', '?')})")
            return desc, payload
    except Exception:
        pass
    return None, None


def _our_server_pids() -> list[int]:
    """PIDs of OUR OWN web app server processes (cmdline contains this
    server.py) — candidates for the stop-and-restart option. Linux/devcontainer."""
    import glob
    me = os.getpid()
    pids: list[int] = []
    for cmdline_file in glob.glob("/proc/[0-9]*/cmdline"):
        try:
            raw = open(cmdline_file, "rb").read().decode("utf-8", "replace")
        except OSError:
            continue
        parts = [p for p in raw.split("\0") if p]
        if any("server.py" in p and "webapp" in p for p in parts):
            try:
                pid = int(cmdline_file.split("/")[2])
            except (IndexError, ValueError):
                continue
            if pid != me:
                pids.append(pid)
    return sorted(set(pids))


def _next_free_port(host: str, preferred: int, max_tries: int = 10) -> int:
    for p in range(preferred + 1, preferred + 1 + max_tries):
        if not _port_in_use(host, p):
            return p
    raise SystemExit(
        f"ERROR: ports {preferred}..{preferred + max_tries} are all in use.\n"
        f"To fix: stop the running web app instances (ps aux | grep '[s]erver.py', "
        f"then kill <PID>), or start on a port of your choice with --port <PORT>.")


def _resolve_launch_port(host: str, preferred: int, open_browser: bool = True) -> int:
    """Free port → use it. Occupied → identify the occupant, present options,
    and resolve. Never kills anything it cannot identify as its own web app."""
    if not _port_in_use(host, preferred):
        return preferred

    desc, ping = _who_is_on(host, preferred)
    stale = bool(ping) and ping.get("webapp_version") != _webapp_version()
    if desc:
        state = ("⚠️ STALE — it predates this checkout (it will keep serving old code "
                 "until restarted)") if stale else "current"
        print(f"\nPort {preferred} is already in use by: {desc} — {state}.")
    else:
        print(f"\nPort {preferred} is already in use by an unknown process "
              f"(not a OrBeats web app — it will NOT be touched).")

    pids = _our_server_pids()
    options: list[tuple[str, str]] = []  # (menu label, action)
    if desc:
        options.append((f"use the existing instance at http://{host}:{preferred} "
                        f"(open it in the browser; no new server started)", "use_existing"))
    options.append(("start a FRESH instance on the next free port "
                    "(the existing listener keeps running)", "next_port"))
    if desc and pids:
        options.append((f"STOP the running web app instance(s) (PID {', '.join(map(str, pids))}) "
                        f"and start fresh on {preferred}", "kill_and_take"))

    # Smart defaults: a CURRENT instance of ours → reuse it; a STALE one of ours
    # → stop + restart on the same port (the classic pain this resolver exists
    # for); an unknown occupant → never kill, take the next port.
    if desc and not stale:
        default_action = "use_existing"
    elif desc and stale and pids:
        default_action = "kill_and_take"
    else:
        default_action = "next_port"
    default = next((i for i, (_l, a) in enumerate(options, 1) if a == default_action), 1)

    print("How would you like to proceed?")
    for i, (label, _action) in enumerate(options, 1):
        marker = "   ← default" if i == default else ""
        print(f"  [{i}] {label}{marker}")

    choice = default
    interactive = False
    try:
        import sys as _sys
        interactive = _sys.stdin.isatty()
    except Exception:
        interactive = False
    if interactive:
        try:
            raw = input(f"Choose [1-{len(options)}] (Enter = {default}): ").strip()
            if raw:
                try:
                    picked = int(raw)
                except ValueError:
                    picked = -1
                if 1 <= picked <= len(options):
                    choice = picked
                else:
                    print(f"  ⚠️ '{raw}' is not one of the options — using the default ({default}).")
                    choice = default
        except EOFError:
            choice = default
    else:
        print(f"  (non-interactive context — taking option {default} automatically)")

    action = options[choice - 1][1]
    if action == "use_existing":
        if open_browser:
            import webbrowser
            webbrowser.open(f"http://{host}:{preferred}")
        print(f"Existing instance: http://{host}:{preferred} — nothing new started. "
              "(If it behaves oddly, it may be stale — re-run and choose the "
              "stop-and-restart option to replace it with this checkout's code.)")
        raise SystemExit(0)
    if action == "kill_and_take":
        import os
        import signal
        import time as _time
        for pid in pids:
            try:
                os.kill(pid, signal.SIGTERM)
            except OSError as e:
                print(f"  ⚠️ could not stop PID {pid} ({e}) — it may already be gone.")
        for _ in range(20):
            if not _port_in_use(host, preferred):
                print(f"Stopped the stale instance(s) — starting fresh on {preferred}.")
                return preferred
            _time.sleep(0.25)
        print("⚠️ the port did not free in time after stopping the instance(s). "
              "To fix: check what still holds it (ps aux | grep '[s]erver.py', "
              "kill the PID manually) — falling back to the next free port automatically.")
    return _next_free_port(host, preferred)


if __name__ == "__main__":
    main()
