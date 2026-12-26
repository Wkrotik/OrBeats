"""OrBeats routes: local settings, public discovery, closed-title library writes."""

import datetime
import ipaddress
import urllib.parse

import library_manager as library  # Initializes the bundled tools path before sibling imports.

# isort: split
import extras_manager as extras
import first_setup
import release_updates
from adapters import beatsaver, config, paths
from fastapi import APIRouter, HTTPException, Request
from fastapi.responses import Response
from phone_access import is_phone

router = APIRouter(prefix="/api/orbis")


def settings():
    return config.load_config()


def guarded(fn, *args):
    try:
        return fn(*args)
    except (ValueError, OSError, RuntimeError, EOFError) as e:
        raise HTTPException(400, str(e)) from e
    except Exception as e:
        raise HTTPException(503, "PS4 operation failed: " + str(e)) from e


@router.get("/settings")
def read_settings(request: Request):
    cfg = settings()
    a = cfg.get("ps4", {})
    return {
        "name": "OrBeats",
        "ip": a.get("ip", ""),
        "port": a.get("ftp_port", 2121),
        "user": a.get("ftp_user", "anonymous"),
        "password_set": bool(a.get("ftp_password")),
        "phone": is_phone(request),
        "template": "" if is_phone(request) else cfg.get("additive_template", ""),
        "updates": {
            "state": "not_checked",
            "message": "Check official GitHub releases for app and plugin updates.",
        },
    }


def connection_address(body):
    value = body.get("ip")
    try:
        if not isinstance(value, str):
            raise ValueError("IP must be text")
        return str(ipaddress.ip_address(value.strip()))
    except ValueError as exc:
        raise HTTPException(400, "Enter an IP address only, without :2121. GoldHEN FTP port 2121 is set automatically.") from exc


@router.post("/connection/test")
def test_connection(body: dict):
    ip = connection_address(body)
    guarded(library.test_connection, {"ps4": {"ip": ip, "ftp_port": 2121, "ftp_user": "anonymous", "ftp_password": ""}})
    return {"ok": True, "ip": ip, "port": 2121}


@router.post("/settings")
def save_settings(body: dict, request: Request):
    if is_phone(request) and "template" in body:
        raise HTTPException(403, "The conversion seed is a file on the computer. Change it there.")
    try:
        ip = connection_address(body)
        cfg = settings()
        a = cfg.setdefault("ps4", {})
        a.update(ip=ip, ftp_port=2121, ftp_user="anonymous", ftp_password="")
        cfg["additive_template"] = str(body.get("template", cfg.get("additive_template", "")))
        config.save_config(cfg)
        return {"ok": True}
    except (KeyError, ValueError) as e:
        raise HTTPException(400, str(e))


@router.get("/setup")
def setup_status():
    return guarded(first_setup.local_status, settings())


@router.post("/setup/{action}")
def setup_action(action: str):
    functions = {"request": first_setup.request, "collect": first_setup.collect, "finish": first_setup.finish}
    if action not in functions:
        raise HTTPException(400, "Unknown first-setup action")
    return guarded(functions[action], settings())


@router.post("/recovery/install-lock")
def recover_install_lock(body: dict):
    if body.get("confirm_all_writers_stopped") is not True:
        raise HTTPException(400, "Confirm Beat Saber and all OrBeats/import scripts are closed on every computer")
    def recover():
        with first_setup.operation("Checking explicit installation-lock recovery"):
            return library.recover_install_lock(settings())
    return guarded(recover)


@router.get("/search")
def search(q: str = "", sort: str = "Latest", period: str = "all", page: int = 0):
    if (
        sort not in ["Latest", "Rating", "Relevance", "Curated"]
        or period not in ["all", "month", "week"]
        or not 0 <= page <= 100
    ):
        raise HTTPException(400, "Invalid search filter")
    args = {"q": q[:200], "sortOrder": sort}
    if period != "all":
        args["from"] = (
            datetime.datetime.now(datetime.timezone.utc) - datetime.timedelta(days=30 if period == "month" else 7)
        ).isoformat()
    try:
        return beatsaver._get_json(
            "https://api.beatsaver.com/search/text/" + str(page) + "?" + urllib.parse.urlencode(args)
        )
    except beatsaver.BeatSaverError as e:
        raise HTTPException(502, str(e))


@router.post("/map/{key}/check")
def check_map(key: str):
    return guarded(library.core.check_map, key)


@router.post("/library/remove")
def remove_maps(body: dict):
    return guarded(library.remove_many, settings(), body.get("ids"))


@router.get("/map/{key}")
def detail(key: str):
    import re

    if not re.fullmatch("[0-9a-fA-F]{1,12}", key):
        raise HTTPException(400, "Invalid BeatSaver key")
    try:
        return beatsaver._get_json("https://api.beatsaver.com/maps/id/" + key.lower())
    except beatsaver.BeatSaverError as e:
        raise HTTPException(e.status or 502, str(e))


@router.get("/library")
def installed():
    return {"songs": guarded(library.catalog, settings())}


@router.get("/library/{id}/cover")
def cover(id: str):
    return Response(
        guarded(library.media, settings(), id, "cover"),
        media_type="image/png", headers={"Cache-Control": "private, max-age=3600"}
    )


@router.get("/library/{id}/preview")
def preview(id: str):
    return Response(
        guarded(library.media, settings(), id, "preview"),
        media_type="audio/wav", headers={"Cache-Control": "private, max-age=3600"}
    )


@router.delete("/library/{id}")
def remove(id: str):
    return guarded(library.remove, settings(), id)


@router.get("/plugin")
def plugin_version():
    return guarded(library.plugin_status, settings(), paths.PROJECT_DIR / "orbeats.prx")


@router.post("/plugin")
def deploy_plugin():
    artifact = paths.PROJECT_DIR / "orbeats.prx"
    if not artifact.is_file():
        raise HTTPException(409, "Build the plugin first; no verified release artifact is bundled.")
    return guarded(library.deploy_plugin, settings(), artifact)


@router.get("/extras")
def extras_version():
    return guarded(extras.status, settings(), paths.PROJECT_DIR / "orbeats_extras.prx")


@router.post("/extras")
def deploy_extras():
    artifact = paths.PROJECT_DIR / "orbeats_extras.prx"
    if not artifact.is_file():
        raise HTTPException(409, "Extras is not bundled in this build")
    return guarded(extras.deploy, settings(), artifact)


@router.get("/updates")
def updates():
    artifact = paths.PROJECT_DIR / "orbeats.prx"
    extra = paths.PROJECT_DIR / "orbeats_extras.prx"
    main_version = library.binary_version(library.elf_from_fself(artifact.read_bytes())) if artifact.is_file() else None
    extras_version = extras.version(library.elf_from_fself(extra.read_bytes())) if extra.is_file() else None
    return release_updates.check(main_version, extras_version)


@router.post("/updates/{kind}")
def install_release(kind: str):
    if kind not in ("main", "extras"):
        raise HTTPException(400, "Unknown plugin")
    return guarded(release_updates.install, settings(), kind)
