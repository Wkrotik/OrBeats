"""The app's own steps on a fake PS4 folder: `make host`, then `pytest tests/test_app.py`.

What the app writes is read back with the plugin's own code. The songs are made from sample-map, which belongs to this project.
ORBEATS_ONLINE=1 adds the tests that ask BeatSaver and GitHub.
"""
import hashlib, json, os, shutil, subprocess, wave
from pathlib import Path

import pytest

APP = Path(__file__).resolve().parents[1]
PLUGIN = APP.parent / "plugin"
LINE = b"/data/GoldHEN/plugins/orbeats.prx"
online = pytest.mark.skipif(not os.environ.get("ORBEATS_ONLINE"), reason="set ORBEATS_ONLINE=1 to use the network")


class Console:
    def __init__(self, root):
        self.root = root
        self.goldhen, self.game = root / "data/GoldHEN", root / "data/GoldHEN/AFR/CUSA12878"
        self.additive, self.own = self.game / "additive", root / "data/orbeats"
        self.ini, self.plugin = self.goldhen / "plugins.ini", self.goldhen / "plugins/orbeats.prx"
        (root / "data").mkdir()

    def run(self, *args, fails=None):
        env = os.environ | {"ORBEATS_ROOT": str(self.root), "ORBEATS_ASSETS": str(APP / "build/assets")}
        done = subprocess.run([APP / "build/host/orbtool", *map(str, args)], capture_output=True, text=True, env=env, timeout=200)
        noise = "\n".join(line for line in done.stderr.splitlines() if not line.startswith("[app]"))
        if fails is None:
            assert done.returncode == 0 and not noise, (args, done.returncode, done.stderr[-3000:])
        else:
            assert done.returncode == 1 and fails in done.stderr, (args, done.stderr[-3000:])
        return done.stdout

    def setup(self, *steps):
        return json.loads(self.run("setup", *steps))

    def files(self):
        return {str(p.relative_to(self.root)): p.read_bytes() for p in self.root.rglob("*") if p.is_file()}


@pytest.fixture
def console(tmp_path):
    return Console(tmp_path)


@pytest.fixture(scope="session")
def reader(tmp_path_factory):
    out = tmp_path_factory.mktemp("reader") / "read_library"
    native = PLUGIN / "tests/native"
    subprocess.run(["clang++", "-std=c++17", "-g", "-fsanitize=address,undefined", f"-I{PLUGIN}/include", f"-I{native}", f"-I{native}/sdk", native / "read_library.cpp", "-o", out], check=True)

    def read(console):
        """The song ids, their score identities and the switches, as Beat Saber would see them."""
        lines = subprocess.run([out, console.additive / "library.bin", "1", console.additive], capture_output=True, text=True, check=True).stdout.splitlines()
        return ([l.split()[0] for l in lines if l.startswith("bsd_additive_")], [l[6:] for l in lines if l.startswith("score=")],
                next((l[9:] for l in lines if l.startswith("settings=")), None))
    return read


# ---- The plugin -----------------------------------------------------------------------------------------
def test_first_setup(console, reader):
    state = console.setup()
    assert not state["ready"] and not state["installed"] and state["offer"] == state["bundled"] and state["bundled"]
    console.additive.mkdir(parents=True)
    old = [console.game / "template-request.txt", console.game / "template-source.bundle", console.additive / "template.bundle"]
    for path in old:
        path.write_bytes(b"copy\n")  # Up to 0.2.0 songs were built from a copy of one of the game's.
    state = console.setup("plugin")
    assert state["ready"] and state["fits"] and state["enabled"] and state["installed"] == state["bundled"] and not state["offer"] and not state["problem"]
    assert not [p for p in old if p.exists()]
    assert console.ini.read_bytes() == b"[CUSA12878]\n" + LINE + b"\n"
    assert reader(console) == ([], [], None)
    before = console.files()
    console.setup("plugin")
    assert console.files() == before, "installing twice changed something"
    console.run("remove", "bsd_additive_" + "0" * 24, fails="no longer installed")


OTHER = b"\xef\xbb\xbf[default]\r\n/data/GoldHEN/plugins/other.prx=true\r\n\r\n[CUSA00001]\r\n/data/x.prx=false\r\n"


@pytest.mark.parametrize("before, after", [
    (OTHER, OTHER + b"\r\n[CUSA12878]\r\n" + LINE + b"\r\n"),
    (b"[CUSA12878]\n/data/GoldHEN/plugins/beat_saber_deluxe.prx", b"[CUSA12878]\n" + LINE),
    (b"[CUSA12878]\n" + LINE + b"=false\n\n[X]\na\n", b"[CUSA12878]\n" + LINE + b"\n\n[X]\na\n"),
    (b"[CUSA12878]\n" + LINE + b"\n/data/GoldHEN/plugins/orbeats_extras.prx\n/data/ui.prx=false\n", b"[CUSA12878]\n" + LINE + b"\n/data/ui.prx=false\n"),
    (b"[CUSA12878]\n/data/GoldHEN/plugins/orbeats_extras.prx\n" + LINE + b"=true\n", b"[CUSA12878]\n" + LINE + b"=true\n"),
    (b"[CUSA12878]\n/data/ui.prx\n\n[X]\na\n", b"[CUSA12878]\n/data/ui.prx\n" + LINE + b"\n\n[X]\na\n"),
])
def test_plugins_ini(console, before, after):
    """Every line that is not ours keeps every byte."""
    console.goldhen.mkdir()
    console.ini.write_bytes(before)
    assert console.setup("plugin")["enabled"]
    assert console.ini.read_bytes() == after


def test_plugins_ini_for_every_game(console):
    console.goldhen.mkdir()
    bad = b"[default]\n" + LINE + b"\n"
    console.ini.write_bytes(bad)
    console.run("setup", "plugin", fails="plugins.ini")
    assert console.ini.read_bytes() == bad and not console.plugin.exists()


def test_from_two_plugins(console, reader):
    """Up to 0.8080 the extras were a plugin of their own, and the desktop app kept notes for itself."""
    console.setup("plugin")
    current = console.plugin.read_bytes()
    version = console.setup()["installed"].encode()
    assert current.count(b"ORB_SETTINGS_V1") == 1 and current.count(version + b" started") == 1
    assert version.decode() == (APP.parent / "VERSION").read_text().strip()  # One version for the app and its plugin.
    older = current.replace(b"ORB_SETTINGS_V1", b"-" * 15).replace(version + b" started ===", b"0.8080 started ==")
    console.plugin.write_bytes(older)
    console.ini.write_bytes(b"[CUSA12878]\n" + LINE + b"\n/data/GoldHEN/plugins/orbeats_extras.prx\n")
    gone = [console.goldhen / "plugins/orbeats_extras.prx", console.goldhen / "plugins/orbeats-extras.log", console.goldhen / "plugins/orbeats-extras-health.txt",
            console.game / "bs_log.txt", console.additive / "companion-protocol.json", console.game / "game_data_requests.txt"]
    for path in gone:
        path.write_bytes(b"off\n")
    other = console.goldhen / "plugins/unrelated.prx"
    other.write_bytes(b"x")
    state = console.setup()
    assert not state["fits"] and not state["enabled"] and state["installed"] == "0.8080" and state["offer"] == version.decode()
    state = console.setup("plugin")
    assert state["fits"] and state["enabled"] and console.plugin.read_bytes() == current
    assert (console.own / "previous-orbeats.prx").read_bytes() == older
    assert not [p for p in gone if p.exists()] and other.exists()
    assert reader(console)[2] == "11101"  # The health warning had been kept on purpose.


def test_unknown_file_in_place_of_the_plugin(console):
    console.setup("plugin")
    console.plugin.write_bytes(b"something else")
    state = console.setup()
    assert not state["fits"] and "unknown file" in state["problem"]


# ---- Songs ----------------------------------------------------------------------------------------------
@pytest.fixture(scope="session")
def maps(tmp_path_factory):
    """Five versions of the sample map. 1c has a mod effect, 1e only empty leftovers of one."""
    root = tmp_path_factory.mktemp("maps")

    def copy(name, file=None, **more):
        shutil.copytree(APP / "tests/sample-map", root / name)
        info = json.loads((root / name / "Info.dat").read_text())
        info["_songName"] = f"Sample {name}"
        if file:
            chart = json.loads((root / name / file).read_text())
            (root / name / file).write_text(json.dumps(chart | more))
        else:
            info |= more
        (root / name / "Info.dat").write_text(json.dumps(info))
    copy("1a")
    copy("1b", _beatsPerMinute=140)
    copy("1c", "Easy.dat", customData={"environment": [{"id": "x", "active": False}]})
    copy("1d", _previewDuration=9)
    copy("1e", "ExpertPlus.dat", customData={"fakeColorNotes": [], "environment": []})
    return sorted(root.iterdir())


def original_hash(folder):
    """The map's identity on BeatSaver and ScoreSaber: Info.dat, then the files it lists."""
    files = {p.name.lower(): p for p in folder.iterdir()}
    raw = files["info.dat"].read_bytes()
    info = json.loads(raw.decode("utf-8-sig"))
    if "difficultyBeatmaps" in info:
        names = [info["audio"]["audioDataFilename"]] + [n for d in info["difficultyBeatmaps"] for n in (d["beatmapDataFilename"], d["lightshowDataFilename"])]
    else:
        names = [d["_beatmapFilename"] for s in info["_difficultyBeatmapSets"] for d in s["_difficultyBeatmaps"]]
    return hashlib.sha1(raw + b"".join(files[n.lower()].read_bytes() for n in names)).hexdigest()


def test_songs(console, reader, maps):
    console.setup("plugin")
    ids = []
    for folder in maps:
        name, changes = console.run("install", folder).split(" ", 1)
        ids.append(name)
        with wave.open(str(console.additive / f"{name}-media/preview.wav")) as clip:
            assert (clip.getframerate(), clip.getnchannels(), clip.getsampwidth()) == (44100, 2, 2) and 1 <= clip.getnframes() / 44100 <= 30.01
        details = json.loads((console.additive / f"{name}-media/map-info.json").read_text())
        assert details["id"] == folder.name and details.get("orbeatsChanges", []) == json.loads(changes)
        assert bool(json.loads(changes)) == (folder.name == "1c")
    # Reading also compares every file with the size and checksum in the list.
    assert reader(console)[:2] == (ids, [original_hash(folder) for folder in maps])
    before = console.files()
    console.run("install", maps[-1])  # Again: replaced in place, never listed twice.
    assert console.files() == before
    assert console.run("recode", console.additive / "library.bin") == "same\n"

    # A damaged or missing list stops everything instead of losing songs.
    library = console.additive / "library.bin"
    good = library.read_bytes()
    library.write_bytes(good[:-1] + bytes([good[-1] ^ 1]))
    console.run("remove", ids[0], fails="damaged")
    library.unlink()
    console.run("install", maps[0], fails="list is missing")
    library.write_bytes(good)

    # Several at once, one that is not there, then the rest.
    console.run("remove", ids[0], "bsd_additive_" + "0" * 24, fails="no longer installed")
    assert reader(console)[0] == ids
    console.run("remove", ids[0], ids[2])
    assert reader(console)[0] == [i for i in ids if i not in (ids[0], ids[2])]
    assert not [p for i in (ids[0], ids[2]) for p in console.additive.glob(i + "*")]
    console.run("remove", *[i for i in ids if i not in (ids[0], ids[2])])
    assert reader(console)[0] == [] and sorted(p.name for p in console.additive.iterdir()) == ["library.bin"]
    console.run("install", maps[0])
    assert reader(console)[0] == [ids[0]] and not [p for p in console.files() if ".orbeats-new" in p]


# ---- The screens ----------------------------------------------------------------------------------------
@online
def test_settings_and_selection(console, reader, maps):
    console.run("ui", "wait", "cross", "wait")  # A new console opens on Setup, where one press does everything.
    assert console.setup()["ready"]
    for folder in maps[:4]:
        console.run("install", folder)
    ids = reader(console)[0]
    console.run("ui", "wait", "r1", "wait", "square", "right", "cross", "square", "cross", "wait")
    assert reader(console)[0] == ids[:2]  # The newest songs come first in the library.
    console.run("ui", "wait", "r1", "wait", "square", "triangle", "square", "right", "cross", "wait")  # Cancel.
    assert reader(console)[0] == ids[:2]
    console.run("ui", "wait", "r1", "wait", "square", "triangle", "square", "cross", "wait")
    assert reader(console)[0] == []
    # Settings: hide maps (off), your songs, their tab (off), ScoreSaber, health warning (off), shop banner
    console.run("ui", "wait", "r1", "r1", "cross", "down", "down", "cross", "down", "down", "cross")
    assert reader(console)[2] == "10101" and json.loads((console.own / "settings.json").read_text()) == {"hide_unsupported": False}
    console.run("ui", "wait", "r1", "r1", "cross", "down", "down", "cross", "down", "down", "cross")
    assert reader(console)[2] == "11111" and json.loads((console.own / "settings.json").read_text()) == {"hide_unsupported": True}


@online
def test_live_checks(console):
    fits = [json.loads(line)["fit"] for line in console.run("check", "1a0ba", "56ad9").splitlines()]
    assert fits == ["exact", "changed"]
    console.setup("latest")
