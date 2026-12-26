"""Read-only requests to the public BeatSaver API."""

from __future__ import annotations

import json
import urllib.error
import urllib.request

_UA = "OrBeats-WebApp"


class BeatSaverError(RuntimeError):
    """BeatSaver API failure (network, or map deleted/missing → 404)."""

    def __init__(self, message: str, status: int | None = None):
        super().__init__(message)
        self.status = status


def _get_json(url: str, timeout: int = 20) -> dict:
    req = urllib.request.Request(url, headers={"User-Agent": _UA})
    try:
        with urllib.request.urlopen(req, timeout=timeout) as resp:
            return json.loads(resp.read().decode("utf-8"))
    except urllib.error.HTTPError as e:
        raise BeatSaverError(f"BeatSaver API {e.code} for {url}", status=e.code) from e
    except Exception as e:  # network/timeout/parse
        raise BeatSaverError(f"BeatSaver API request failed: {e}") from e
