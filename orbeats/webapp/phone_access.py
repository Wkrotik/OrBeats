"""Opt-in use of the companion from a phone on the same local network.

The companion itself stays bound to this computer. Turning phone access on opens a second
listener on one private address. It serves nothing except a pairing page until a phone enters
the one-time code shown on the computer, and afterwards only the companion's own routes.

Conversion, FFmpeg and the FTP connection all stay on the computer; the phone is a remote
control. Traffic is plain HTTP, so this is for a trusted home network and is off by default.
"""

from __future__ import annotations

import hashlib
import ipaddress
import json
import os
import re
import secrets
import socket
import threading
import time
from http.cookies import SimpleCookie
from urllib.parse import urlsplit

from adapters import config, paths
from fastapi import APIRouter, HTTPException, Request
from starlette.requests import Request as RawRequest
from starlette.responses import HTMLResponse, JSONResponse

COOKIE = "orbeats_phone"
PORT = 8766
ALPHABET = "ABCDEFGHJKMNPQRSTUVWXYZ23456789"  # No 0/O or 1/I/L to mistype.
CODE_LENGTH, CODE_SECONDS, CODE_ATTEMPTS = 8, 600, 10
SESSION_SECONDS, MAX_PHONES = 90 * 86400, 8
STATE = paths.WEBAPP_DATA_DIR / "phone-access.json"
SCOPE = "orbeats.phone"  # Set by the gate only; a client cannot supply ASGI scope keys.

READ = re.compile(
    r"/|/static/(companion\.(css|js|webmanifest)|orbeats(-\d+)?\.(svg|png)|map-placeholder\.svg)"
    r"|/api/install-queue|/api/jobs/lines|/api/orbis/(?!phone).+"
)
WRITE = re.compile(r"/api/install-queue(/[\w-]+)?|/api/jobs/cancel|/api/orbis/(?!phone).+")


def is_phone(request) -> bool:
    return bool(request.scope.get(SCOPE))


def local_address(console=""):
    """The private address of the interface that reaches the PS4, or the default one."""
    for target in (console, "10.255.255.255", "192.168.255.255"):
        try:
            if not target or ipaddress.ip_address(target).is_loopback:
                continue
            # Connecting a UDP socket only selects a route. No packet is sent.
            with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
                probe.connect((target, 9))
                address = ipaddress.ip_address(probe.getsockname()[0])
        except (OSError, ValueError):
            continue
        if address.is_private and not address.is_loopback and not address.is_link_local and not address.is_unspecified:
            return str(address)
    raise ValueError("No private network address found. Connect this computer to the same network as your phone.")


class PhoneAccess:
    def __init__(self, state=None):
        self._state_path = state or STATE
        self._lock = threading.RLock()
        self._server = self._thread = None
        self._host = ""
        self._code, self._code_expires, self._attempts = "", 0.0, 0
        self._error = ""
        self._saved = self._load()

    # -- persisted state: preference, port and hashed phone sessions -------
    def _load(self):
        try:
            data = json.loads(self._state_path.read_text(encoding="utf-8"))
            phones = [
                {"id": str(p["id"])[:16], "name": str(p["name"])[:60], "hash": str(p["hash"]), "paired": float(p["paired"])}
                for p in data["phones"][:MAX_PHONES] if re.fullmatch(r"[0-9a-f]{64}", str(p["hash"]))
            ]
            port = data["port"] if type(data["port"]) is int and 1024 <= data["port"] <= 65535 else PORT
            return {"enabled": data["enabled"] is True, "port": port, "phones": phones}
        except (OSError, ValueError, KeyError, TypeError):
            return {"enabled": False, "port": PORT, "phones": []}

    def _save(self):
        temporary = self._state_path.with_suffix(".tmp")
        descriptor = os.open(temporary, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
        with os.fdopen(descriptor, "w", encoding="utf-8") as file:
            json.dump(self._saved, file)
        os.replace(temporary, self._state_path)

    # -- listener ----------------------------------------------------------
    def enable(self, app, console=""):
        with self._lock:
            if self._server is None:
                self._start(app, local_address(console))
            self._saved["enabled"] = True
            self._save()
            self.new_code()

    def resume(self, app, console=""):
        """Reopen after a restart when the user left it on. Never blocks the companion from starting."""
        if not self._saved["enabled"]:
            return
        try:
            with self._lock:
                if self._server is None:
                    self._start(app, local_address(console))
        except (ValueError, OSError) as exc:
            self._error = "Phone access could not restart: " + str(exc)

    def _start(self, app, address):
        import uvicorn

        listener = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        try:
            if os.name != "nt":  # On Windows this option would let two programs share the port.
                listener.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
            try:
                listener.bind((address, self._saved["port"]))
            except OSError:
                listener.bind((address, 0))
            listener.listen(64)
            self._saved["port"] = listener.getsockname()[1]
            self._host = f"{address}:{self._saved['port']}"
            self._server = uvicorn.Server(uvicorn.Config(
                PhoneGate(app, self), log_level="warning", access_log=False, lifespan="off", ws="none",
                server_header=False, timeout_graceful_shutdown=5,
            ))
            self._thread = threading.Thread(
                target=self._server.run, kwargs={"sockets": [listener]}, daemon=True, name="phone-access"
            )
            self._thread.start()
            self._error = ""
        except BaseException:
            listener.close()
            self._server = self._thread = None
            self._host = ""
            raise

    def disable(self):
        with self._lock:
            server, thread = self._server, self._thread
            self._server = self._thread = None
            self._host = self._code = self._error = ""
            self._saved["enabled"] = False
            self._save()
        if server:
            server.should_exit = True
            thread.join(10)

    # -- pairing -----------------------------------------------------------
    def new_code(self):
        with self._lock:
            if self._server is None:
                raise ValueError("Turn phone access on first.")
            self._code = "".join(secrets.choice(ALPHABET) for _ in range(CODE_LENGTH))
            self._code_expires, self._attempts = time.monotonic() + CODE_SECONDS, 0

    def pair(self, code, name=""):
        """Exchange the one-time code for a session token, or return None."""
        supplied = re.sub(r"[\s-]", "", str(code)[:40]).upper()
        with self._lock:
            valid = bool(self._code) and time.monotonic() < self._code_expires
            if not valid or not secrets.compare_digest(supplied.encode(), self._code.encode()):
                self._attempts += 1
                if self._attempts >= CODE_ATTEMPTS:
                    self._code = ""
                return None
            self._code = ""
            token = secrets.token_urlsafe(32)
            phone = {"id": secrets.token_hex(4), "name": _device(name), "hash": _digest(token), "paired": time.time()}
            self._saved["phones"] = [*self._saved["phones"], phone][-MAX_PHONES:]
            self._save()
            return token

    def recognises(self, token):
        digest, now = _digest(token), time.time()
        with self._lock:
            return bool(token) and any(
                secrets.compare_digest(p["hash"], digest) and now - p["paired"] < SESSION_SECONDS
                for p in self._saved["phones"]
            )

    def forget(self, phone_id=""):
        """Sign out one phone, or every phone when no ID is given."""
        with self._lock:
            self._saved["phones"] = [p for p in self._saved["phones"] if phone_id and p["id"] != phone_id]
            self._save()

    @property
    def host(self):
        return self._host

    def status(self):
        with self._lock:
            left = int(self._code_expires - time.monotonic()) if self._code else 0
            code = self._code if left > 0 else ""
            url = f"http://{self._host}" if self._server else ""
            return {
                "enabled": self._server is not None, "url": url, "error": self._error,
                "code": f"{code[:4]}-{code[4:]}" if code else "", "expires_in": max(0, left),
                # The code travels in the fragment, which browsers never send to a server or log.
                "qr": _qr(f"{url}/pair#{code}") if code else "",
                "phones": [{k: p[k] for k in ("id", "name", "paired")} for p in self._saved["phones"]],
            }


def _digest(token):
    return hashlib.sha256(token.encode()).hexdigest()


def _device(agent):
    for word, name in (("iPhone", "iPhone"), ("iPad", "iPad"), ("Android", "Android phone")):
        if word in str(agent):
            return name
    return "Browser"


def _qr(text):
    import segno

    return segno.make(text, error="m").svg_inline(scale=5, border=3, dark="#101714", light="#ffffff", svgclass=None,
                                                  lineclass=None, omitsize=True)


class PhoneGate:
    """Everything a phone sends passes here before it can reach the companion."""

    def __init__(self, app, access):
        self.app, self.access = app, access

    async def __call__(self, scope, receive, send):
        if scope["type"] != "http":
            return
        request = RawRequest(scope, receive)
        response = await self.refuse(request)
        if response is None:
            # The companion only trusts its own loopback name. Host, origin and session were checked above.
            headers = [(k, v) for k, v in scope["headers"] if k not in (b"host", b"origin", b"cookie")]
            await self.app({**scope, "headers": [*headers, (b"host", b"127.0.0.1")], SCOPE: True}, receive, send)
            return
        response.headers["Cache-Control"] = "no-store"
        response.headers["Referrer-Policy"] = "no-referrer"
        await response(scope, receive, send)

    async def refuse(self, request):
        """Return a response that ends the request here, or None to let it through."""
        # The router matches this decoded path. The rebuilt URL would end at an encoded "?".
        path, method = request.scope["path"], request.method
        if request.headers.get("host") != self.access.host:
            return JSONResponse({"detail": "Unknown address"}, status_code=403)
        if method not in ("GET", "HEAD"):
            origin = urlsplit(request.headers.get("origin", ""))
            if origin.scheme != "http" or origin.netloc != self.access.host:
                return JSONResponse({"detail": "Cross-origin changes are refused"}, status_code=403)
        if path == "/pair" and method == "POST":
            return await self.pair(request)
        if not self.access.recognises(_cookie(request)):
            if method == "GET" and path in ("/", "/pair"):
                return _pair_page()
            return JSONResponse({"detail": "This phone is not paired. Reload the page and enter a new code."}, status_code=401)
        if path == "/pair":
            return HTMLResponse('<meta http-equiv="refresh" content="0;url=/">')
        if not (READ if method in ("GET", "HEAD") else WRITE).fullmatch(path):
            return JSONResponse({"detail": "This is only available on the computer."}, status_code=404)
        return None

    async def pair(self, request):
        body = b""
        async for chunk in request.stream():
            body += chunk
            if len(body) > 200:
                return JSONResponse({"detail": "Invalid code"}, status_code=400)
        try:
            code = json.loads(body)["code"]
        except (ValueError, KeyError, TypeError):
            return JSONResponse({"detail": "Invalid code"}, status_code=400)
        token = self.access.pair(code, request.headers.get("user-agent", ""))
        if token is None:
            return JSONResponse(
                {"detail": "That code is wrong or has expired. Show a new code on the computer."}, status_code=403)
        response = JSONResponse({"ok": True})
        response.set_cookie(COOKIE, token, max_age=SESSION_SECONDS, httponly=True, samesite="strict", path="/")
        return response


def _cookie(request):
    # A malformed cookie from another app on the same address must not hide the valid one.
    for part in request.headers.get("cookie", "").split(";"):
        try:
            morsel = SimpleCookie(part.strip()).get(COOKIE)
        except Exception:
            continue
        if morsel:
            return morsel.value
    return ""


def _pair_page():
    nonce = secrets.token_urlsafe(16)
    response = HTMLResponse(PAIR_PAGE.replace("NONCE", nonce))
    response.headers["Content-Security-Policy"] = (
        f"default-src 'none'; style-src 'nonce-{nonce}'; script-src 'nonce-{nonce}'; connect-src 'self'; "
        "form-action 'none'; frame-ancestors 'none'; base-uri 'none'"
    )
    return response


# Scanning the QR code only fills in the form. Link previews therefore cannot use up the code.
PAIR_PAGE = """<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<meta name="color-scheme" content="light dark"><title>Pair with OrBeats</title><style nonce="NONCE">
:root{--bg:#f5f5f1;--card:#fff;--ink:#222723;--muted:#5f665f;--line:#d5dacf;--accent:#306950;--on:#fff}
@media(prefers-color-scheme:dark){:root{--bg:#101714;--card:#19231e;--ink:#edf3e9;--muted:#a0afa3;--line:#3a493f;--accent:#b4d99c;--on:#19231e}}
*{box-sizing:border-box}body{margin:0;min-height:100vh;min-height:100dvh;display:grid;place-items:center;padding:20px;background:var(--bg);color:var(--ink);font:16px/1.6 system-ui,sans-serif}
main{width:min(400px,100%);background:var(--card);border:1px solid var(--line);border-radius:22px;padding:28px}
h1{margin:0 0 8px;font-size:26px;letter-spacing:-.5px}p{margin:0 0 20px;color:var(--muted)}label{display:block;font-weight:650;margin-bottom:8px}
input,button{width:100%;font:inherit;border-radius:12px;padding:14px}input{border:1px solid var(--line);background:var(--bg);color:var(--ink);font-size:24px;letter-spacing:4px;text-align:center;text-transform:uppercase}
button{margin-top:14px;border:0;background:var(--accent);color:var(--on);font-weight:700}button:disabled{opacity:.6}:focus-visible{outline:3px solid var(--accent);outline-offset:3px}#status{margin:14px 0 0;min-height:26px}
</style></head><body><main><h1>Pair this phone</h1><p>On your computer, open OrBeats, then Console &amp; settings, then Use on your phone.</p>
<form id="form"><label for="code">Pairing code</label><input id="code" autocomplete="one-time-code" autocapitalize="characters" spellcheck="false" maxlength="12" required>
<button id="go">Pair phone</button><p id="status" role="status"></p></form></main><script nonce="NONCE">
const code=document.getElementById("code"),go=document.getElementById("go"),out=document.getElementById("status");
code.value=decodeURIComponent(location.hash.slice(1)).slice(0,12);history.replaceState(null,"","/pair");
document.getElementById("form").addEventListener("submit",async e=>{e.preventDefault();go.disabled=true;out.textContent="Pairing…";
try{const r=await fetch("/pair",{method:"POST",headers:{"Content-Type":"application/json"},body:JSON.stringify({code:code.value})});
const d=await r.json();if(!r.ok)throw Error(d.detail);location.replace("/")}catch(x){out.textContent=x.message||"Could not reach the computer.";go.disabled=false}});
</script></body></html>"""


ACCESS = PhoneAccess()
router = APIRouter(prefix="/api/orbis/phone")


def _computer_only(request):
    if is_phone(request):
        raise HTTPException(403, "Change phone access on the computer.")


def console_address():
    try:
        return str(config.load_config().get("ps4", {}).get("ip", ""))
    except Exception:
        return ""  # Phone access also works before the console is configured.


@router.get("")
def phone_status(request: Request):
    _computer_only(request)
    return ACCESS.status()


@router.post("/{action}")
def phone_action(action: str, request: Request, body: dict | None = None):
    _computer_only(request)
    try:
        if action == "enable":
            ACCESS.enable(request.app, console_address())
        elif action == "disable":
            ACCESS.disable()
        elif action == "code":
            ACCESS.new_code()
        elif action == "forget":
            ACCESS.forget(str((body or {}).get("id", "")))
        else:
            raise HTTPException(404, "Unknown phone access action")
    except (ValueError, OSError) as exc:
        raise HTTPException(400, str(exc)) from exc
    return ACCESS.status()
