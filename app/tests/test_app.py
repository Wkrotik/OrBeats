"""The app's own steps on a fake PS4 folder: `make host`, then `pytest tests/test_app.py`.

What the app writes is read back with the plugin's own code. The songs are made from sample-map, which belongs to this project.
ORBEATS_ONLINE=1 adds the tests that ask BeatSaver and GitHub.
"""
import array, base64, hashlib, io, json, os, re, shutil, struct, subprocess, time, urllib.parse, urllib.request, wave, zipfile
from pathlib import Path

import pytest

import bsm
import unity_fixture

APP = Path(__file__).resolve().parents[1]
PLUGIN = APP.parent / "plugin"
LINE = b"/data/orbeats/orbeats.prx"
FORMER = b"/data/GoldHEN/plugins/orbeats.prx"
online = pytest.mark.skipif(not os.environ.get("ORBEATS_ONLINE"), reason="set ORBEATS_ONLINE=1 to use the network")


class Console:
    def __init__(self, root):
        self.root = root
        self.goldhen, self.own = root / "data/GoldHEN", root / "data/orbeats"
        self.songs, self.ini, self.plugin = self.own / "songs", self.goldhen / "plugins.ini", self.own / "orbeats.prx"
        # Where the files were up to 0.8.
        self.former_game, self.former_mods, self.former_plugin = self.goldhen / "AFR/CUSA12878", root / "data/bsmods", self.goldhen / "plugins/orbeats.prx"
        (root / "data").mkdir()

    def run(self, *args, fails=None, mods=0, player=0):  # player: the number of the PS4 profile, or 0 when the system does not say.
        env = os.environ | {"ORBEATS_ROOT": str(self.root), "ORBEATS_ASSETS": str(APP / "build/assets"), "ORBEATS_MOD_SOURCE": "/data/repo/"} | {"ORBEATS_MODS": str(mods), "ORBEATS_PLAYER": str(player)}
        if not env.get("ORBEATS_ONLINE"):
            env["ORBEATS_HTTP_FIXTURES"] = "1"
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

    def read(console, raw=False):
        """The song ids, their score identities and the switches, as Beat Saber would see them."""
        lines = subprocess.run([out, console.songs / "library.bin", "1", console.songs], capture_output=True, text=True, check=True).stdout.splitlines()
        if raw:
            return lines
        return ([l.split()[0] for l in lines if l.startswith("bsd_additive_")], [l[6:] for l in lines if l.startswith("score=")],
                next((l[9:] for l in lines if l.startswith("settings=")), None), [l[5:].split("|") for l in lines if l.startswith("pack=")])
    return read


# ---- The plugin -----------------------------------------------------------------------------------------
def test_first_setup(console, reader):
    state = console.setup()
    assert not state["ready"] and not state["installed"] and state["offer"] == state["bundled"] and state["bundled"]
    (console.former_game / "additive").mkdir(parents=True)
    old = [console.former_game / "template-request.txt", console.former_game / "template-source.bundle", console.former_game / "additive/template.bundle"]
    for path in old:
        path.write_bytes(b"copy\n")  # Up to 0.2.0 songs were built from a copy of one of the game's.
    state = console.setup("plugin")
    assert state["ready"] and state["fits"] and state["enabled"] and state["installed"] == state["bundled"] and not state["offer"] and not state["problem"]
    assert not [p for p in old if p.exists()] and not console.former_game.exists()
    assert console.ini.read_bytes() == b"[CUSA12878]\n" + LINE + b"\n"
    assert reader(console) == ([], [], None, [])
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
    older = current.replace(b"ORB_SETTINGS_V1", b"-" * 15).replace(version + b" started ===", b"0.8080".ljust(len(version)) + b" started ===")
    console.plugin.write_bytes(older)
    console.ini.write_bytes(b"[CUSA12878]\n" + LINE + b"\n/data/GoldHEN/plugins/orbeats_extras.prx\n")
    gone = [console.goldhen / "plugins/orbeats_extras.prx", console.goldhen / "plugins/orbeats-extras.log", console.goldhen / "plugins/orbeats-extras-health.txt",
            console.former_game / "bs_log.txt", console.former_game / "additive/companion-protocol.json", console.former_game / "game_data_requests.txt"]
    (console.goldhen / "plugins").mkdir()
    (console.former_game / "additive").mkdir(parents=True)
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
    assert (console.own / "chosen/mod-menu-extras.txt").read_text() == "health 0\n"  # The health warning had been kept on purpose.


@pytest.mark.parametrize("before, new", [("0.6.0", b" ORB_SONGS_500"), ("0.7.0", b" ORB_ADDONS_V1")])
def test_update_from(console, reader, maps, before, new):
    """The plugin of 0.6.0 takes 64 songs only, and the one of 0.7.0 has no add-ons, so the app asks for its update first. The songs stay."""
    console.setup("plugin")
    song = console.run("install", maps[0]).split()[0]
    current = console.plugin.read_bytes()
    version = console.setup()["installed"].encode()
    older = current.replace(new, b"\0" * len(new)).replace(version + b" started", before.encode().ljust(len(version)) + b" started")
    assert older != current and len(older) == len(current)
    console.plugin.write_bytes(older)
    state = console.setup()
    assert not state["ready"] and not state["fits"] and state["installed"] == before and state["offer"] == version.decode()
    assert console.setup("plugin")["ready"] and console.plugin.read_bytes() == current and reader(console)[0] == [song]


def age(console):
    """Puts everything where 0.8 had it."""
    (console.goldhen / "plugins").mkdir(exist_ok=True)
    console.former_game.mkdir(parents=True)
    console.former_mods.mkdir()
    old = console.plugin.read_bytes().replace(b" ORB_MODS_V2", b"\0" * 12)
    console.former_plugin.write_bytes(old)
    console.plugin.unlink()
    console.ini.write_bytes(b"[CUSA12878]\n" + FORMER + b"\n/data/GoldHEN/plugins/vivify-test.prx\n")
    console.songs.rename(console.former_game / "additive")
    shutil.rmtree(console.own / "models", ignore_errors=True)
    shutil.rmtree(console.own / "chosen", ignore_errors=True)
    for name in ("sabers", "platforms", "characters", "camera/MovementScripts", "replays"):
        (console.former_mods / name).mkdir(parents=True)
    kept = {"sabers/Blade.bsm": "models/sabers/Blade.bsm", "platforms/SimplePlat.plat": "models/stages/SimplePlat.plat", "characters/Me.bsm": "models/characters/Me.bsm",
            "camera/First person.json": "camera/First person.json", "camera/MovementScripts/turn.json": "camera/MovementScripts/turn.json", "replays/one.bsr": "replays/one.bsr",
            "custom-models.txt": "chosen/models.txt", "character.txt": "chosen/character.txt", "camera.txt": "chosen/mod-tv-camera.txt", "replay.txt": "chosen/mod-replays.txt"}
    for name in kept:
        (console.former_mods / name).write_text(f"{name}\n\n")
    (console.own / "settings.json").write_text('{"hide_unsupported":false,"automatic_packs":false}')
    (console.former_game / "settings.json").write_text('{"songs":true,"scoresaber":false,"camera":true}')
    (console.goldhen / "plugins/orbeats-logo.png").write_bytes(b"logo")
    (console.former_game / "log.txt").write_text("log")
    return kept


def test_one_folder(console, reader, maps):
    """Up to 0.8 the files were in four places. All of them move, whatever is not OrBeats' stays, and a move that was interrupted goes on."""
    console.setup("plugin")
    songs = [console.run("install", m).split()[0] for m in maps[:2]]
    kept = age(console)
    (console.former_mods / "vivify").mkdir()
    (console.former_mods / "vivify/test.log").write_text("mine")
    state = console.setup()
    assert not state["ready"] and state["installed"] and not state["problem"]
    # Interrupted after the first files: some models are in the new place already, one of them with the name of another.
    (console.own / "models/sabers").mkdir(parents=True)
    (console.own / "models/sabers/Blade.bsm").write_text("newer")
    assert console.setup("plugin")["ready"]
    assert reader(console)[0] == songs and console.ini.read_bytes() == b"[CUSA12878]\n" + LINE + b"\n/data/GoldHEN/plugins/vivify-test.prx\n"
    for old, new in kept.items():
        assert (console.own / new).read_text() == ("newer" if "Blade" in new else "view 0\n" if "replays.txt" in new else f"{old}\n\n")
    left = {name for name in console.files() if not name.startswith("data/orbeats/")}
    assert left == {"data/GoldHEN/plugins.ini", "data/bsmods/vivify/test.log", "data/bsmods/sabers/Blade.bsm"}
    settings = json.loads((console.own / "settings.json").read_text())
    assert not settings["hide_unsupported"] and not settings["automatic_packs"] and settings["songs"] and "scoresaber" not in settings


def test_damaged_list_is_not_moved(console, maps):
    console.setup("plugin")
    console.run("install", maps[0])
    age(console)
    library = console.former_game / "additive/library.bin"
    library.write_bytes(library.read_bytes()[:-1])
    before = {k: v for k, v in console.files().items()}
    console.run("setup", "plugin", fails="damaged")
    assert console.files() == before


def test_remove_everything(console, maps):
    console.goldhen.mkdir()
    console.ini.write_bytes(OTHER)
    console.setup("plugin")
    console.run("install", maps[0])
    (console.own / "models/sabers/deep/er").mkdir(parents=True)
    (console.own / "models/sabers/deep/er/file").write_text("x")
    assert not console.setup("remove")["ready"]
    assert console.files() == {"data/GoldHEN/plugins.ini": OTHER + b"\r\n[CUSA12878]\r\n"} and not console.own.exists()
    assert console.setup("plugin")["ready"]  # And from the start again.


def test_unknown_file_in_place_of_the_plugin(console):
    console.setup("plugin")
    console.plugin.write_bytes(b"something else")
    state = console.setup()
    assert not state["fits"] and "unknown file" in state["problem"]
    console.run("setup", "plugin", fails="unknown file")
    assert console.plugin.read_bytes() == b"something else"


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
        with wave.open(str(console.songs / f"{name}-media/preview.wav")) as clip:
            assert (clip.getframerate(), clip.getnchannels(), clip.getsampwidth()) == (44100, 2, 2) and 1 <= clip.getnframes() / 44100 <= 30.01
        details = json.loads((console.songs / f"{name}-media/map-info.json").read_text())
        assert details["id"] == folder.name and details.get("orbeatsChanges", []) == json.loads(changes)
        assert bool(json.loads(changes)) == (folder.name == "1c")
    # Reading also compares every file with the size and checksum in the list.
    assert reader(console)[:2] == (ids, [original_hash(folder) for folder in maps])
    before = console.files()
    console.run("install", maps[-1])  # Again: replaced in place, never listed twice.
    assert console.files() == before
    assert console.run("recode", console.songs / "library.bin") == "same\n"

    # A damaged or missing list stops everything instead of losing songs.
    library = console.songs / "library.bin"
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
    assert not [p for i in (ids[0], ids[2]) for p in console.songs.glob(i + "*")]
    console.run("remove", *[i for i in ids if i not in (ids[0], ids[2])])
    assert reader(console)[0] == [] and sorted(p.name for p in console.songs.iterdir()) == ["library.bin"]
    console.run("install", maps[0])
    assert reader(console)[0] == [ids[0]] and not [p for p in console.files() if ".orbeats-new" in p]


def fnv1a(data):
    value = 0xCBF29CE484222325
    for byte in data:
        value = (value ^ byte) * 0x100000001B3 & (1 << 64) - 1
    return value


def fill(console, count):
    """Turns a library with one song into one with `count`, all alike except for their ids."""
    library = console.songs / "library.bin"
    data = library.read_bytes()
    first = data[28:65].decode()
    assert struct.unpack_from("<I", data, 20)[0] == 1 and first.startswith("bsd_additive_")
    names = [first] + [f"bsd_additive_{n:024x}" for n in range(1, count)]
    body = struct.pack("<I", count) + b"".join(data[24:28] + name.encode() + data[65:] for name in names)
    library.write_bytes(data[:8] + struct.pack("<IQ", len(body), fnv1a(body)) + body)
    details = json.loads((console.songs / f"{first}-media/map-info.json").read_text())
    score = (console.songs / f"{first}-score-source.bin").read_bytes()
    for number, name in enumerate(names[1:], 1):
        own = score[:8] + name.encode() + score[45:-8]
        (console.songs / f"{name}-score-source.bin").write_bytes(own + struct.pack("<Q", fnv1a(own)))
        shutil.copytree(console.songs / f"{first}-media", console.songs / f"{name}-media", copy_function=os.link)
        info = console.songs / f"{name}-media/map-info.json"
        info.unlink()
        info.write_text(json.dumps(details | {"id": f"f{number:04x}"}))
        os.link(console.songs / f"{first}.bundle", console.songs / f"{name}.bundle")
    return names


def test_full_library(console, reader, maps):
    console.setup("plugin")
    console.run("install", maps[0])
    names = fill(console, 500)
    assert reader(console)[0] == names
    assert [line.split()[0] for line in console.run("library").splitlines()] == names
    assert console.run("recode", console.songs / "library.bin") == "same\n"
    before = (console.songs / "library.bin").read_bytes()
    console.run("install", maps[1], fails="can hold 500 songs")
    assert (console.songs / "library.bin").read_bytes() == before
    assert not [p for p in console.songs.iterdir() if p.name.split(".")[0].removesuffix("-media").removesuffix("-score-source") not in names + ["library"]]
    console.own.mkdir(exist_ok=True)
    (console.own / "playlists.json").write_text(json.dumps({"playlists": [{"name": f"List {i}", "maps": [f"f{n:04x}" for n in range(1, 500)]} for i in range(12)]}))
    console.run("packs")
    assert [(name, len(re.findall("Sample", songs))) for _, name, songs in reader(console)[3]][:12] == [(f"List {i}", 499) for i in range(12)]
    console.run("remove", *names[1:499])
    assert reader(console)[0] == [names[0], names[499]]
    console.run("install", maps[1])
    assert len(reader(console)[0]) == 3


def test_clips(console, maps, tmp_path):
    """Previews: BeatSaver's MP3 files and our own WAV files, as they are played."""
    def heard(source):
        console.run("clip", source, tmp_path / "out")
        samples = array.array("h", (tmp_path / "out").read_bytes())
        assert len(samples) % 2 == 0 and samples[0::2] == samples[1::2]
        return samples[0::2]
    tone = heard(APP / "tests/tone.mp3")  # 1000 Hz for 1.5 seconds, in one channel at 44.1 kHz.
    middle = tone[24000:48000]
    ups = sum(a < 0 <= b for a, b in zip(middle, middle[1:]))
    assert 1.5 <= len(tone) / 48000 < 1.6 and abs(ups - 500) <= 1 and 3000 < max(middle) < 6000
    console.setup("plugin")
    song = console.run("install", maps[0]).split()[0]
    path = console.songs / f"{song}-media/preview.wav"
    console.run("clip", path, tmp_path / "out")
    with wave.open(str(path)) as clip:
        assert abs((tmp_path / "out").stat().st_size / 4 / 48000 - clip.getnframes() / 44100) < 0.001
    good = (APP / "tests/tone.mp3").read_bytes()
    for number, bad in enumerate((b"", b"RIFF", path.read_bytes()[:46], path.read_bytes().replace(b"WAVEfmt ", b"WAVEfmt?", 1), b"\xff\xfb" * 40, b"\0" * 5000, good[:100])):
        (tmp_path / "bad").write_bytes(bad)
        console.run("clip", tmp_path / "bad", tmp_path / "out", fails="can't be played")
    (tmp_path / "bad").write_bytes(good[:3000] + good[3200:] + b"x" * 999)
    console.run("clip", tmp_path / "bad", tmp_path / "out")  # A damaged part is skipped.


MODDED = PLUGIN / "tests/data/mods-v3.dat"


def test_mods(console, reader, maps, tmp_path):
    """A difficulty that needs mods is left out, or kept as it was made when they are installed. Bits: 1 Noodle Extensions, 2 Mapping Extensions, 4 Chroma."""
    console.setup("plugin")
    folder = tmp_path / "2a"
    shutil.copytree(APP / "tests/sample-map", folder)
    info = json.loads((folder / "Info.dat").read_text())
    entry = info["_difficultyBeatmapSets"][0]["_difficultyBeatmaps"][1]
    result = {}
    for name, requirements, suggestions in (("noodle", ["Noodle Extensions", "Mapping Extensions-More Lanes"], ["Chroma"]), ("chroma", [], ["Chroma", "Cinema"]),
                                            ("vivify", ["Noodle Extensions", "Vivify"], [])):
        entry["_customData"] = {"_requirements": requirements, "_suggestions": suggestions}
        chart = json.loads(MODDED.read_text())
        if name == "chroma":  # Everything has its place in the grid.
            chart |= {"colorNotes": [n for n in chart["colorNotes"] if n["d"] < 9], "obstacles": chart["obstacles"][:1], "bpmEvents": []}
        (folder / "ExpertPlus.dat").write_text(json.dumps(chart))
        (folder / "Info.dat").write_text(json.dumps(info))
        for mods in (0, 1, 3, 4, 7):
            report = json.loads(console.run("convert", "-", folder, mods=mods))
            assert json.loads(console.run("check-files", folder, 12, mods=mods))["notes"] == report["changes"]
            result[name, mods] = report["changes"], "ExpertPlus" in report["stats"]
    uses = lambda names: [f"Uses {names} (Expert+)"]
    assert result["noodle", 7] == (uses("Noodle Extensions, Mapping Extensions, Chroma"), True) and result["noodle", 3] == (uses("Noodle Extensions, Mapping Extensions"), True)
    assert result["chroma", 7] == result["chroma", 4] == (["Removes Cinema: the background video (Expert+)"] + uses("Chroma"), True)
    for case, why in ((("noodle", 0), "needs Noodle Extensions and Mapping Extensions, which you can install"), (("noodle", 1), "needs Mapping Extensions, which"), (("noodle", 4), "needs Noodle"),
                      (("vivify", 0), "made for "), (("vivify", 7), "made for ")):
        assert len(result[case][0]) == 1 and result[case][0][0].startswith("Leaves out Expert+: " + why) and not result[case][1], result[case]
    assert all(result["chroma", m][1] and "Removes Chroma" in result["chroma", m][0][0] for m in (0, 3))

    # In the list the plugin finds which song needs what. Without such songs the list stays as it was before there were mods.
    plain = console.run("install", maps[0]).split()[0]
    before = (console.songs / "library.bin").read_bytes()
    entry["_customData"] = {"_requirements": ["Mapping Extensions"], "_suggestions": ["Chroma"]}
    (folder / "Info.dat").write_text(json.dumps(info))
    modded = console.run("install", folder, mods=6).split()[0]
    assert before[:8] == b"BSDALIB4" and (console.songs / "library.bin").read_bytes()[:8] == b"BSDALIB5"
    lines = reader(console, raw=True)
    assert [l for l in lines if l.startswith("mods=")] == ["mods=6"] and lines.index("mods=6") > next(i for i, l in enumerate(lines) if l.startswith(modded))
    assert console.run("recode", console.songs / "library.bin") == "same\n"
    console.run("remove", modded)
    assert (console.songs / "library.bin").read_bytes() == before and reader(console)[0] == [plain]


def tag(console, name, *tags):
    path = console.songs / f"{name}-media/map-info.json"
    path.write_text(json.dumps(json.loads(path.read_text()) | {"tags": list(tags) or None}))


def test_packs(console, reader, maps):
    """What the game shows beside "All songs", read with the plugin's own code. It also checks every picture."""
    console.setup("plugin")
    names = [console.run("install", folder).split()[0] for folder in maps]

    def packs():
        console.run("packs")
        return [(name, songs.split("Sample ")[1:]) for _, name, songs in reader(console)[3]]

    assert packs() == []
    for name, tags in zip(names, (["rock", "tech"], ["rock", "k-pop"], ["k-pop", "speed"], ["hip-hop-rap", "tech"], [])):
        tag(console, name, *tags)
    assert packs() == [("K-Pop", ["1b ", "1c"]), ("Rock", ["1a ", "1b"])]  # One song is no pack, and "tech" is no style of music.
    before = console.files()
    assert len(packs()) == 2 and console.files() == before, "nothing had changed"
    own = console.own / "playlists.json"
    own.write_text(json.dumps({"playlists": [{"name": "  Für Partys 🎵\n", "maps": ["1d", "gone", "1a", "1d"]}, {"name": "Empty", "maps": ["gone"]}, {"name": "Rock", "maps": ["1e"]}]}))
    assert packs() == [("Für Partys 🎵", ["1d ", "1a"]), ("Rock", ["1e"]), ("K-Pop", ["1b ", "1c"]), ("Rock", ["1a ", "1b"])]
    ids = [row[0] for row in reader(console)[3]]
    assert len(set(ids)) == 4 and sorted(p.stem for p in (console.songs / "packs").iterdir()) == sorted(ids)
    own.write_text("{damaged")
    (console.own / "settings.json").write_text('{"automatic_packs": false}')
    assert packs() == [] and not list((console.songs / "packs").iterdir())
    (console.own / "settings.json").unlink()
    (console.own / "pack-pictures.json").write_text("[1]")
    assert len(packs()) == 2
    for path in (console.songs / "packs").iterdir():
        path.unlink()
    assert len(packs()) == 2  # The pictures are back.


# ---- The screens ----------------------------------------------------------------------------------------
INSTALLED = ["ui", "done", "up", "right", "right", "cross", "down", "done"]  # The third view of Maps.


def test_parallel():
    subprocess.run([APP / "build/host/parallel_test"], check=True, timeout=20)


@pytest.fixture
def reply(console, monkeypatch):
    monkeypatch.setenv("ORBEATS_HTTP_FIXTURES", "1")
    folder = console.root / "data/http"
    folder.mkdir()

    def put(url, body, part=""):
        if not isinstance(body, bytes):
            body = json.dumps(body).encode()
        key = hashlib.sha256((url + "\n" + part).encode()).hexdigest()
        (folder / key).write_bytes(body)
    return put


def map_replies(reply, maps, broken=False):
    cards = []
    for folder in maps:
        url = f"https://cdn.beatsaver.com/{folder.name}.zip"
        raw = io.BytesIO()
        with zipfile.ZipFile(raw, "w") as archive:
            for p in folder.iterdir():
                if not (broken and folder.name == "1d" and p.name == "cover.png"):
                    archive.write(p, p.name)
        data = raw.getvalue()
        assert len(data) <= 65536
        reply(url, f"bytes 0-{len(data) - 1}/{len(data)}\n".encode() + data, "-65536")
        reply(url, b"damaged" if broken and folder.name == "1b" else data)
        cards.append({"id": folder.name, "metadata": {"songName": folder.name, "duration": 10},
                      "versions": [{"hash": original_hash(folder), "downloadURL": url, "diffs": [{"me": True}]}]})
    reply("https://api.beatsaver.com/search/text/0?q=&sortOrder=Rating", {"docs": cards + [cards[0]]})
    reply("https://api.beatsaver.com/search/text/1?q=&sortOrder=Rating", {"docs": []})
    return cards


def test_install_with_changes(console, maps, reader, reply):
    console.setup("plugin")
    (console.own / "mods").mkdir(exist_ok=True)
    (console.own / "mods/mapping-extensions.prx").write_bytes(b"installed")
    map_replies(reply, [maps[2]])
    console.run("ui", "wait", "cross", "cross", "done")
    assert reader(console)[1] == [original_hash(maps[2])]
    cache = json.loads((console.own / "checked-maps.json").read_text())
    assert any(row["fit"] == 2 for row in cache["maps"])


def test_selected_maps(console, maps, reader, reply):
    console.setup("plugin")
    (console.own / "mods").mkdir(exist_ok=True)
    (console.own / "mods/mapping-extensions.prx").write_bytes(b"installed")
    cards = map_replies(reply, maps, broken=True)
    # Choose only fully playable maps. One bad download and one bad cover must not stop the rest.
    console.run("ui", "wait", "options", "triangle", "square", "right", "cross", "done")
    assert reader(console)[1] == [original_hash(maps[i]) for i in (0, 4)]
    cache = json.loads((console.own / "checked-maps.json").read_text())
    assert cache["mods"] == 2 and len(cache["maps"]) == len(cards)
    assert {row["map"] for row in cache["maps"] if row["fit"] == 2} == {original_hash(maps[2])}
    # Keep installed songs untouched; the rest arrive in grid order, including the changed map.
    map_replies(reply, maps)
    console.run("ui", "wait", "options", "triangle", "square", "cross", "done")
    assert reader(console)[1] == [original_hash(maps[i]) for i in (0, 4, 1, 2, 3)]
    assert not list(console.own.rglob("*.orbeats-new"))


def test_batch_playlist(console, maps, reader, reply):
    console.setup("plugin")
    (console.own / "mods").mkdir(exist_ok=True)
    (console.own / "mods/mapping-extensions.prx").write_bytes(b"installed")
    cards = map_replies(reply, maps)
    console.run("install", maps[0])
    reply("https://api.beatsaver.com/playlists/search/0?q=&order=Curated", {"docs": [{"playlistId": 7, "name": "Local"}]})
    reply("https://api.beatsaver.com/playlists/search/1?q=&order=Curated", {"docs": []})
    reply("https://api.beatsaver.com/playlists/id/7/0", {"maps": [{"map": c} for c in cards]})
    reply("https://api.beatsaver.com/playlists/id/7/1", {"maps": []})
    console.run("ui", "wait", "r2", "done", "cross", "wait", "square", "cross", "done")
    assert reader(console)[1] == list(map(original_hash, maps))
    assert json.loads((console.own / "playlists.json").read_text())["playlists"] == [{"name": "Local", "maps": [m.name for m in maps]}]


def test_selection(console, reader, maps, reply):
    console.run("ui", "done", "cross", "done")  # A new console opens on Setup, where one press does everything.
    assert console.setup()["ready"]
    for folder in maps[:4]:
        console.run("install", folder)
    ids = reader(console)[0]
    console.run(*INSTALLED, "options", "right", "cross", "square", "down", "cross", "cross", "done")
    assert reader(console)[0] == ids[:2]  # The newest songs come first in the library.
    console.run(*INSTALLED, "square", "triangle", "square", "down", "cross", "right", "cross", "done")  # Cancel.
    assert reader(console)[0] == ids[:2]
    console.run(*INSTALLED, "square", "triangle", "square", "down", "cross", "cross", "done")
    assert reader(console)[0] == []


# ---- Models ---------------------------------------------------------------------------------------------
MODELS = APP / "tests/models"


@pytest.mark.parametrize("original, expected", [("clone.reesaber", "clone"), ("effects.json", "effects"), ("body.vrm", "body")])
def test_convert_models(console, tmp_path, original, expected):
    """The expected files come from the former converter in Python, which the first models in the game were made with."""
    report = json.loads(console.run("bsm", tmp_path, MODELS / original))
    assert "error" not in report and bsm.differences(bsm.read(tmp_path / f"{original}.bsm"), bsm.read(MODELS / f"{expected}.bsm")) == []


@pytest.mark.parametrize('shader,intensity,rgb', [('BeatSaber P/Complete', 0., (0.25, 0.5, 0.125)),
                                                  ('BeatSaber/Cosmic Fresnel', 0., (1., 1., 1.)),
                                                  ('BeatSaber/Cosmic Fresnel', 1., (1., 1., 1.))])
def test_shader_properties(console, tmp_path, shader, intensity, rgb):
    raw = tmp_path / 'material.bloq'
    raw.write_bytes(unity_fixture.notes(shader, intensity))
    console.run('bsm', tmp_path, raw)
    model = bsm.read(tmp_path / 'material.bloq.bsm')
    assert len(model['pictures']) == int(intensity)
    if not intensity:
        assert all(m[5:] == (*rgb, 1.) for m in model['materials'])


@pytest.mark.parametrize('live', [0., 0.6, 1.])
def test_lit_note_colors(console, tmp_path, live):
    raw = tmp_path / 'lit.bloq'
    raw.write_bytes(unity_fixture.notes('BeatSaber P/Complete (Fog)', floats=[('_CustomDiff', live), ('_Glow', 1.), ('_Ambient', 0.)]))
    console.run('bsm', tmp_path, raw)
    model = bsm.read(tmp_path / 'lit.bloq.bsm')
    for mesh in model['meshes']:
        kind, _, flags, _, glow, *rgba = model['materials'][mesh['material']]
        assert kind == 1 and glow == 1
        # Glow controls bloom, not whether the faces have shading.
        levels = mesh['color'][::4]
        assert min(levels) < max(levels) < 255
        fixed = (0.25, 0.5, 0.125)
        if mesh['hand'] == 9 or not live:  # Bombs use the saved white _Color, not the hand.
            assert not flags & 1 and rgba[:3] == pytest.approx([x * (1 - live) + live for x in fixed])
        else:
            assert flags & 1 and flags >> 16 == round(255 * (1 - live))
            assert rgba == [*fixed, 1.]


@pytest.mark.parametrize('shader,diffuse,mix', [('BeatSaber Tach/Complete', '_DiffCol', '_DiffAuto'),
                                                ('BeatSaber/Uber', '_AlbedoColor', '_CustomColorsAlbedo')])
@pytest.mark.parametrize('custom', [0., 1.])
def test_saber_diffuse(console, tmp_path, shader, diffuse, mix, custom):
    raw = tmp_path / 'blade.saber'
    raw.write_bytes(unity_fixture.notes(shader, saber=True, diffuse=diffuse, floats=[('_CustomColors', custom), (mix, custom), ('_Glow', 1.)]))
    console.run('bsm', tmp_path, raw)
    model = bsm.read(tmp_path / 'blade.saber.bsm')
    assert {mesh['hand'] for mesh in model['meshes']} == {1, 2}
    for mesh in model['meshes']:
        _, _, flags, _, _, *rgba = model['materials'][mesh['material']]
        assert flags & 1 == custom and flags >> 16 == 0
        assert rgba == [0.25, 0.5, 0.125, 1.]


def test_note_models(console):
    console.setup("plugin")
    # A saber of the same name must not hide the original or receive the note selection.
    console.run("add-model", MODELS / "effects.json", 1, "Cubes")
    raw = console.own / "models/notes/Cubes.bloq"
    raw.write_bytes(unity_fixture.notes())
    assert {m["kind"]: m["converted"] for m in map(json.loads, console.run("models").splitlines())} == {0: True, 3: False}
    console.run("convert-models")
    model = bsm.read(raw.with_suffix(".bsm"))
    assert (model["kind"], model["name"], model["author"], model["hide"], model["trail"]) == (3, "Nine cubes", "OrBeats", 1, 0.75)
    assert sorted(m["hand"] for m in model["meshes"]) == list(range(1, 10))
    assert model["pictures"] == [(2, 1, bytes([50, 60, 70, 255, 0, 0, 0, 0]))]  # _BaseMap, with a cut-out.
    for mesh in model["meshes"]:
        kind, picture, custom = model["materials"][mesh["material"]][:3]
        assert (kind, picture, custom & 1) == (3, 0, mesh["hand"] != 9)  # Bombs keep their own colours.
        assert all(abs(p) == pytest.approx(0.2) for p in mesh["position"])
    console.run("ui", "done", "r1", "done", "r2", "square", "down", "down", "down", "cross", "cross", "cross", "done")
    choice = console.own / "chosen/notes.txt"
    assert not choice.exists()
    choice.parent.mkdir(exist_ok=True)
    choice.write_text("Cubes\n\n")  # Chosen in the game.
    console.run("remove-models", player=0x10000001)
    assert choice.read_text() == "\n\n" and raw.read_bytes() == unity_fixture.notes()
    assert "tried" in console.run("damage-models", 12, 500, raw)


def test_selected_models(console, reply):
    console.setup("plugin")
    cards = []
    for i, source in enumerate(("clone.reesaber", "effects.json"), 1):
        data = (MODELS / source).read_bytes()
        url = f"https://beatmods.com/files/{i}/{source}"
        reply(url, data)
        cards.append({"id": i, "type": "saber_saber", "name": "Same", "uploader": {}, "downloadUrl": url,
                      "fileHash": hashlib.md5(data).hexdigest(), "fileSize": len(data)})
    reply("https://beatmods.com/api/v3/assets?type=saber_saber&page=1&limit=60", {"assets": cards, "total": 2})
    page = ["ui", "done", "r1", "done"]
    console.run(*page, "options", "triangle", "square", "done")
    folder = console.own / "models/sabers"
    assert sorted(p.name for p in folder.glob("*.bsm")) == ["Same 2.bsm", "Same.bsm"]
    console.run(*page, "r2", "options", "triangle", "square", "cross", "done")
    assert not list(folder.glob("*.bsm"))
    for source in ("clone.reesaber", "effects.json"):
        shutil.copy(MODELS / source, folder / source)
    console.run(*page, "r2", "options", "triangle", "square", "cross", "done")
    assert sorted(p.name for p in folder.glob("*.bsm")) == ["clone.bsm", "effects.bsm"]
    assert (folder / "clone.reesaber").exists() and (folder / "effects.json").exists()


def test_damaged_models(console):
    """Thousands of kinds of damage: a file is refused or converted, and what comes out is always something that the plugin loads."""
    assert "tried" in console.run("damage-models", 7, 1500, *(MODELS / name for name in ("clone.reesaber", "effects.json", "body.vrm")))


def test_model_library(console):
    console.setup("plugin")
    models = lambda: {m["file"]: m for m in map(json.loads, console.run("models").splitlines())}
    add = lambda number, name: console.run("add-model", MODELS / "effects.json", number, name).strip()
    assert [add(1, "<b>Glow</b>: A/B"), add(2, "glow  A B"), add(1, "Another name"), add(3, "x" * 200), add(4, "..")] == ["b Glow  b   A B", "glow  A B", "b Glow  b   A B", "x" * 60, "Model"]
    assert add(5, "x" * 199) == "x" * 58 + " 2" and add(6, "剣" * 40) == "剣" * 20
    (console.own / "models/characters/Hand made.vrm").write_bytes((MODELS / "body.vrm").read_bytes())  # Copied over FTP.
    (console.own / "models/stages/broken.bsm").write_bytes(b"BSM2")
    found = models()
    assert len(found) == 8 and not found["Hand made"]["converted"] and found["Model"]["id"] == "4" and found["Model"]["author"] == "Someone"
    console.run("convert-models")
    found = models()
    assert len(found) == 8 and found["Hand made"]["converted"] and found["Hand made"]["kind"] == 2 and (console.own / "models/characters/Hand made.vrm").exists()
    # A chosen model that is removed is not chosen any more.
    (console.own / "chosen").mkdir(exist_ok=True)
    (console.own / "chosen/models.txt").write_text("Model\nSomething\n")
    console.run("remove-models")
    assert (console.own / "chosen/models.txt").read_text() == "\nSomething\n"
    assert [p.name for p in (console.own / "models").rglob("*") if p.is_file()] == ["Hand made.vrm"]


def test_choices_of_two_profiles(console):
    """A model is used by one profile. Removing it leaves none behind that is still set to it, whoever removes it."""
    console.setup("plugin")
    one, other, chosen = 0x10000001, 0x1A2B3C4D, console.own / "chosen"
    use = ["ui", "done", "r1", "done", "r2", "cross", "cross", "done"]  # Models, Installed, the first one, its first button.
    files = lambda: {str(p.relative_to(chosen)): p.read_bytes().decode("latin-1") for p in chosen.rglob("*") if p.is_file()}
    file = console.run("add-model", MODELS / "effects.json", 1, "Glow").strip()
    chosen.mkdir(exist_ok=True)
    (chosen / "models.txt").write_text("Old\nSomething\n"), (chosen / "character.txt").write_text("Body\nhidden\n")
    for player in (one, other):
        (chosen / f"{player:08x}").mkdir()
    (chosen / "10000001/models.txt").write_text(f"{file}\nSomething\n")
    before = files()
    console.run(*use, player=one), console.run(*use, player=other)
    assert files() == before  # The first button goes back without changing either profile.
    # Everything that can name a model: the shared files, both profiles, a damaged one, and what is no profile.
    (chosen / "1a2b3c4d/models.txt").write_text(f"{file}\n{file}\n"), (chosen / "10000001/stages.txt").write_text(f"{file}\nOther\n")
    (chosen / "10000002").mkdir(), (chosen / "10000002/models.txt").write_bytes(b"\xff" * 5000)
    for folder in ["000000ff", "ffffffff", "notes"]:
        (chosen / folder).mkdir(), (chosen / folder / "models.txt").write_text(f"{file}\n\n")
    console.run("remove-models", player=other)
    assert files()["10000001/models.txt"] == "\nSomething\n" and files()["1a2b3c4d/models.txt"] == f"\n{file}\n"  # That is a stage with the same name.
    assert files()["10000001/stages.txt"] == f"{file}\nOther\n" and files()["models.txt"] == "Old\nSomething\n"
    assert all(files()[folder + "/models.txt"] == f"{file}\n\n" for folder in ["000000ff", "ffffffff", "notes"])
    console.run("add-model", MODELS / "body.vrm", 2, "Body")
    (chosen / "10000001/character.txt").write_text("Body\nhidden\n")
    console.run("remove-models")
    assert files()["10000001/character.txt"] == files()["character.txt"] == "\nhidden\n"


def test_removed_stages(console):
    """The menu and songs that turn can have a stage of their own."""
    console.setup("plugin")
    chosen = console.own / "chosen/10000001"
    chosen.mkdir(parents=True)
    (console.own / "models/stages/Hall.bsm").write_bytes(b"BSM2")
    (chosen / "models.txt").write_text("Hall\nHall\n"), (chosen / "stages.txt").write_text("Hall\nHall\n")
    console.run("remove-models")
    assert (chosen / "models.txt").read_text() == "Hall\n\n" and (chosen / "stages.txt").read_text() == "\n\n"


@online
@pytest.mark.parametrize("address, moves", [("https://beatmods.com/files/6978/Singapore Skyline Final.plat", True), ("https://beatmods.com/files/6589/Mirror Tunnel (Rainy).plat", False)])
def test_moving_models(console, tmp_path, address, moves):
    """Animations or particles of real stages (plugin/addons/bsm.h). They are other people's work, so none is kept here."""
    asked = urllib.request.Request(urllib.parse.quote(address, safe=":/?="), headers={"User-Agent": "OrBeats-tests"})
    (tmp_path / "stage.plat").write_bytes(urllib.request.urlopen(asked, timeout=60).read())
    report = json.loads(console.run("bsm", tmp_path, tmp_path / "stage.plat"))
    effects, parts, emitters, keys = struct.unpack("<4I", bsm.read(tmp_path / "stage.plat.bsm")["rest"].tobytes()[:16])
    assert "error" not in report and not effects and (parts > 0 and keys > parts if moves else emitters > 0), (report, parts, emitters, keys)


@online
def test_beatmods(console, tmp_path):
    """Finds a saber, installs it and removes it again, with the buttons."""
    console.setup("plugin")
    assert "8195 | Netline | Filletus" in console.run("find-models", 0, "Netline", 0) and "last 1" in console.run("find-models", 0, "Netline", 0)
    page = ["ui", "done", "r1", "done", "triangle", "type:Netline", "done", "cross"]
    console.run(*page, "cross", "done", "cross", "done")
    assert not (console.own / "chosen/models.txt").exists()
    assert sorted(p.name for p in (console.own / "models").rglob("*") if p.is_file()) == ["Netline.bsm", "Netline.info", "Netline.png"]
    assert [json.loads(line)["name"] for line in console.run("models").splitlines()] == ["Netline"]
    console.run(*page, "right", "cross", "cross", "done")
    assert not (console.own / "chosen/models.txt").exists() and console.run("models") == ""


def test_settings(console, reader):
    """The switches of the parts of OrBeats under Mods, and the app's own settings."""
    console.setup("plugin")
    mod_repository(console)
    switches = lambda: {k for k, v in json.loads((console.own / "settings.json").read_text()).items() if v}
    turn = ["cross", "cross", "circle"]
    # Installed, by R2: Custom songs and the Mods page off, then the songs on again.
    mods = ["r1", "r1", "done", "r2", *turn, "right", "right", *turn, "left", "left", *turn]
    # Settings: hide maps (off), packs by style (off).
    console.run("ui", "done", *mods, "r1", "cross", "down", "cross")
    assert switches() == {"songs", "own_tab", "custom_models"} and reader(console)[2] == "1101"


@pytest.mark.parametrize("case", ["usual", "changed", "offline", "current"])
def test_former_parts(console, case):
    """Up to 0.10 some mods were parts of the plugin. An update installs those that were on, with what was chosen for them."""
    console.setup("plugin")
    names = ["leaderboards", "replays", "tv-camera", "menu-extras", "noodle-extensions", "mapping-extensions", "chroma"]
    if case != "offline":
        mod_repository(console)
        index = json.loads((console.root / "data/repo/index.json").read_text())
        index["mods"] = [index["mods"][0] | {"id": n, "name": n} for n in names]
        (console.root / "data/repo/index.json").write_text(json.dumps(index))
    version = (APP.parent / "VERSION").read_text().strip().encode()
    if case != "current":
        console.plugin.write_bytes(console.plugin.read_bytes().replace(b"=== OrBeats v" + version, b"=== OrBeats v0.10.0").replace(b" ORB_MODS_V2", b"\0" * 12))
    settings = {"songs": True, "hide_unsupported": False} | ({"scoresaber": False, "camera": True, "mods": True, "hide_promotion": False} if case == "changed" else {})
    (console.own / "settings.json").write_text(json.dumps(settings))
    (console.own / "chosen").mkdir(exist_ok=True)
    (console.own / "chosen/camera.txt").write_text("Third person\nOne\n"), (console.own / "chosen/replay.txt").write_text("third\n")
    console.run("ui", "done", "cross", "done", "cross")
    installed = [line.split(" | ")[0] for line in console.run("mods").splitlines()]
    assert sorted(installed) == sorted({"usual": ["leaderboards", "replays", "menu-extras"], "changed": names[1:], "offline": [], "current": []}[case])
    assert console.setup()["ready"] and all(f"/mods/{n}.prx".encode() in console.ini.read_bytes() for n in installed)
    chosen = {p.name: p.read_text() for p in (console.own / "chosen").iterdir()}
    if case == "current":
        assert set(chosen) == {"camera.txt", "replay.txt"}
    else:
        assert chosen["mod-tv-camera.txt"] == "Third person\nOne\n" and chosen["mod-replays.txt"] == "view 1\n" and "camera.txt" not in chosen and "replay.txt" not in chosen
        assert chosen.get("mod-menu-extras.txt") == ("banner 0\n" if case == "changed" else None)
        assert not json.loads((console.own / "settings.json").read_text())["hide_unsupported"]


def test_buttons_and_pointer(console):
    """L2 and R2 change the view, and pointing at something and pressing the trigger is the same as choosing it."""
    console.setup("plugin")
    mod_repository(console, warning="Slow.")
    # The first card, then its first button: with the pointer alone.
    console.run("ui", "done", "r1", "r1", "done", "r2", "l2", "l2", "click:200,400", "cross", "done")
    assert console.run("mods") == "sample | Sample | 1.0.0\n" and json.loads((console.own / "mods/sample.json").read_text())["warning"] == "Slow."
    console.run("ui", "done", "r1", "r1", "done", "point:5,5", "click:5,5", "point:off", "r2", "cross", "cross", "cross", "done")
    assert console.run("mods") == ""


def mod_repository(console, **change):
    """A mod repository on the fake PS4, with one mod. Its files are made up: the app does not look into them."""
    repo = console.root / "data/repo"
    (repo / "dist").mkdir(parents=True, exist_ok=True), (repo / "pictures").mkdir(exist_ok=True)
    file = b"mod " + change.get("version", "1.0.0").encode()
    row = {"id": "sample", "name": "Sample", "author": "Someone", "version": "1.0.0", "description": "Does nothing.", "license": "MIT", "origin": "", "orbeats": "0.10.0", "file": "dist/sample.prx",
           "sha256": hashlib.sha256(file).hexdigest(), "bytes": len(file), "picture": "pictures/sample.png"} | change
    (repo / "dist/sample.prx").write_bytes(file)
    shutil.copy(APP / "assets/mods/songs.png", repo / "pictures/sample.png")
    (repo / "index.json").write_text(json.dumps({"schema": 1, "mods": [row, {"id": "../x", "name": "Bad"}, {"id": "newer", "name": "Newer", "version": "9.0.0", "orbeats": "99.0.0", "file": "a", "sha256": "0" * 64, "bytes": 1}]}))
    return row


def test_mod_repository(console):
    console.run("add-mod", "sample", fails="index.json is missing")
    mod_repository(console)
    assert console.run("find-mods") == "sample | Sample | 1.0.0 | 1\nnewer | Newer | 9.0.0 | 0\n"
    console.run("add-mod", "sample", fails="OrBeats plugin is not in GoldHEN's list")
    assert not (console.own / "mods").exists() or not list((console.own / "mods").iterdir())
    console.ini.parent.mkdir(parents=True, exist_ok=True)
    console.ini.write_bytes(b"[default]\r\n/a.prx\r\n[CUSA12878]\r\n/b.prx\r\n")
    console.setup("plugin")
    before = console.ini.read_bytes()
    line = b"/data/orbeats/mods/sample.prx"
    # With the buttons: install, then a newer version, then remove it.
    console.run("ui", "done", "r1", "r1", "done", "cross", "cross", "done")
    assert console.ini.read_bytes() == before.replace(LINE + b"\r\n", LINE + b"\r\n" + line + b"\r\n") and console.run("mods") == "sample | Sample | 1.0.0\n"
    after = console.ini.read_bytes()
    assert sorted(p.name for p in (console.own / "mods").iterdir()) == ["sample.json", "sample.png", "sample.prx"]
    mod_repository(console, version="1.10.0")
    console.run("ui", "done", "r1", "r1", "done", "cross", "cross", "done")
    assert console.run("mods") == "sample | Sample | 1.10.0\n" and (console.own / "mods/sample.prx").read_bytes() == b"mod 1.10.0" and console.ini.read_bytes() == after
    # A wrong file changes nothing.
    mod_repository(console, version="1.11.0", sha256="0" * 64)
    console.run("add-mod", "sample", fails="does not match its checksum")
    assert (console.own / "mods/sample.prx").read_bytes() == b"mod 1.10.0"
    console.run("add-mod", "newer", fails="needs OrBeats 99.0.0")
    # Updating the plugin leaves mods alone.
    console.setup("plugin")
    assert console.ini.read_bytes() == after
    own = console.own / "chosen/10000001"
    own.mkdir(parents=True), (own / "mod-sample.txt").write_text("a 2\n"), (own / "mod-other.txt").write_text("a 2\n"), (console.own / "chosen/mod-sample.txt").write_text("a 1\n")
    console.run("ui", "done", "r1", "r1", "done", "r2", "cross", "right", "cross", "cross", "done")
    assert console.ini.read_bytes() == before and not (console.own / "mods").exists() and not (console.own / "chosen/mod-sample.txt").exists() and [p.name for p in own.iterdir()] == ["mod-other.txt"]
    # Removing OrBeats takes its mods along.
    mod_repository(console), console.run("add-mod", "sample"), console.setup("remove")
    assert console.ini.read_bytes() == b"[default]\r\n/a.prx\r\n[CUSA12878]\r\n/b.prx\r\n" and not console.own.exists()
    console.run("remove-mod", "../orbeats", fails="not a mod")


def test_selected_mods(console, reply):
    console.setup("plugin")
    before = console.ini.read_bytes()
    mod_repository(console, version="2.0.0")
    console.run("add-mod", "sample")
    row = mod_repository(console)
    index = console.root / "data/repo/index.json"
    rows = json.loads(index.read_text())["mods"]
    rows += [row | {"id": "first", "name": "First", "warning": "For debugging only."},
             row | {"id": "broken", "sha256": "0" * 64}, row | {"id": "last", "name": "Last"}, row | {"id": "first"}]
    index.write_text(json.dumps({"schema": 1, "mods": rows}))
    assert console.run("find-mods").count("first | ") == 1
    page = ["ui", "done", "r1", "r1", "done"]
    choose = ["options", "triangle", "square"]
    console.run(*page, *choose, "circle", "done")  # Cancel the warning, including all other installs.
    assert console.run("mods") == "sample | Sample | 2.0.0\n"
    console.run(*page, *choose, "cross", "done")
    assert console.run("mods").splitlines() == ["first | First | 1.0.0", "last | Last | 1.0.0", "sample | Sample | 2.0.0"]
    assert (console.own / "mods/sample.prx").read_bytes() == b"mod 2.0.0"  # No downgrade.
    assert not list((console.own / "mods").glob("broken.*"))
    mod_repository(console, version="2.1.0")
    console.run(*page, "r2", *choose, "cross", "done")  # Update only the mod that has an update.
    assert (console.own / "mods/sample.prx").read_bytes() == b"mod 2.1.0"
    console.run(*page, "r2", *choose, "circle", "done")
    assert len(console.run("mods").splitlines()) == 3
    console.run(*page, "r2", *choose, "cross", "done")
    assert console.ini.read_bytes() == before and console.run("mods") == "" and console.plugin.exists()


def test_damaged_mod_lists(console):
    console.setup("plugin")
    for text in ("", "[]", '{"schema": 2, "mods": []}', '{"schema": 1}', '{"schema": 1, "mods": {}}', '{"schema": 1, "mods": [1, null, {"id": 3}]}'):
        mod_repository(console)
        (console.root / "data/repo/index.json").write_text(text)
        console.run("ui", "done", "r1", "r1", "done", "cross", "done", "circle")
    assert not (console.own / "mods").exists()


def test_first_picture_of_a_gif(console, tmp_path):
    """The rest of an animated cover is never needed. Every shorter start of the file has to say so."""
    def lzw(pixels):  # Codes of 3 bits, with a clear code before each pixel, so that they never grow.
        bits = "".join(format(c, "03b")[::-1] for p in pixels for c in (4, p)) + format(5, "03b")[::-1]
        data = bytes(int(bits[i:i + 8].ljust(8, "0")[::-1], 2) for i in range(0, len(bits), 8))
        return b"\x02" + b"".join(bytes([len(part)]) + part for part in (data[i:i + 200] for i in range(0, len(data), 200))) + b"\0"
    palette = bytes([255, 0, 0, 0, 255, 0, 0, 0, 255, 9, 9, 9])
    head = b"GIF89a" + struct.pack("<HHBBB", 40, 40, 0x81, 0, 0) + palette
    frame = lambda color, own: b"\x21\xf9\x04\0\x0a\0\0\0" + b"\x2c" + struct.pack("<HHHHB", 0, 0, 40, 40, 0x81 if own else 0) + (palette if own else b"") + lzw([color] * 1600)
    for own in (False, True):
        first = head + b"\x21\xffNETSCAPE2.0"[:1] + b"\xff\x0bNETSCAPE2.0\x03\x01\0\0\0" + frame(1, own)
        (tmp_path / "a.gif").write_bytes(first + frame(2, own) * 5 + b";")
        console.run("first-gif", tmp_path / "a.gif", tmp_path / "a.png")
        assert (tmp_path / "a.png").read_bytes()[:4] == b"\x89PNG"
    (tmp_path / "bad.gif").write_bytes(head + b"\x55" * 50)
    console.run("first-gif", tmp_path / "bad.gif", tmp_path / "b.png", fails="damaged")


@online
def test_pictures_are_kept(console, tmp_path):
    """Loaded once, then read from the PS4. The oldest ones make room."""
    console.setup("plugin")
    gif, png = "https://beatmods.com/files/7151/1.gif", "https://beatmods.com/files/8199/1.png"  # The first one has more than 12 MB.
    assert [console.run("picture", a, 263, tmp_path / "p.png") for a in (gif, png, gif, png)] == ["loaded\n"] * 2 + ["kept\n"] * 2
    kept = list((console.own / "cache/new").iterdir())
    assert len(kept) == 2 and all(p.stat().st_size == 8 + 263 * 263 * 3 for p in kept)
    kept[0].write_bytes(b"cut off"), kept[1].write_bytes(b"cut off")
    assert console.run("picture", png, 263, tmp_path / "p.png") == "loaded\n"
    for i in range(170):
        (console.own / f"cache/new/filler-{i}").write_bytes(b"")
    assert console.run("picture", png, 100, tmp_path / "p.png") == "loaded\n" and len(list((console.own / "cache/new").iterdir())) == 1
    assert console.run("picture", png, 263, tmp_path / "p.png") == "kept\n" and len(list((console.own / "cache/new").iterdir())) == 2  # Came back from the old ones.


def test_stage_of_a_map(console, tmp_path):
    """A map can ask for a custom stage. The plugin gets its name."""
    console.setup("plugin")
    for name, stage in (("one", "Dark: Hall "), ("two", None), ("three", "")):
        shutil.copytree(APP / "tests/sample-map", tmp_path / name)
        info = tmp_path / name / "Info.dat"
        data = json.loads(info.read_text())
        data["_songName"] = name
        if stage is not None:
            data.setdefault("_customData", {})["_customEnvironment"] = stage
            data["_customData"]["_customEnvironmentHash"] = "abc"
        info.write_text(json.dumps(data))
    ids = {name: console.run("install", tmp_path / name).split()[0] for name in ("one", "two", "three")}
    console.run("packs")
    lines = (console.songs / "stages.txt").read_text().splitlines()
    assert len(lines) == 1 and lines[0].startswith(ids["one"] + " Dark") and ":" not in lines[0]
    console.run("remove", ids["one"]), console.run("packs")
    assert not (console.songs / "stages.txt").exists()


def test_playlists(console, reader, maps, reply):
    console.setup("plugin")
    for folder in maps:
        console.run("install", folder)

    def packs():
        return [(name, songs.split("Sample ")[1:]) for _, name, songs in reader(console)[3]]

    library = INSTALLED
    # The first playlist asks for its name, then its songs are shown. The newest song comes first in the library.
    console.run(*library, "square", "right", "cross", "square", "cross", "type: Party ", "done")
    assert packs() == [("Party", ["1e ", "1d"])]
    console.run(*library, "down", "right", "right", "square", "square", "cross", "cross", "done")  # Another song into the same one.
    assert packs() == [("Party", ["1e ", "1d ", "1c"])]
    console.run(*library, "square", "square", "cross", "down", "cross", "type:Calm", "done")
    assert packs() == [("Party", ["1e ", "1d ", "1c"]), ("Calm", ["1e"])]
    console.run(*library, "triangle", "down", "cross", "square", "square", "down", "cross", "done")  # Take the first song out of it.
    assert packs() == [("Party", ["1d ", "1c"]), ("Calm", ["1e"])]
    console.run(*library, "triangle", "down", "cross", "square", "square", "down", "down", "cross", "type:Loud", "done")
    assert packs() == [("Loud", ["1d ", "1c"]), ("Calm", ["1e"])]
    console.run(*library, "square", "square", "circle", "circle", "triangle", "down", "down", "cross", "square", "square", "down", "down", "down", "cross", "done")
    assert packs() == [("Loud", ["1d ", "1c"])] and len(reader(console)[0]) == 5  # The playlist is gone, not its song.
    console.run(*library, "triangle", "down", "cross", "square", "triangle", "square", "down", "down", "down", "down", "cross", "cross", "done")  # Remove its songs.
    assert packs() == [] and len(reader(console)[0]) == 3 and json.loads((console.own / "playlists.json").read_text()) == {"playlists": []}


@online
def test_beatsaver_playlists(console, reader):
    console.setup("plugin")
    # Curated playlists, a long one, "Install all", and stopped after a while.
    lists = [line.rsplit(" | ", 1) for line in console.run("lists", "", 0).splitlines()[:-1]]
    long = next(i for i, (_, maps) in enumerate(lists) if int(maps.split()[0]) > 25)
    page = ["ui", "done", "up", "right", "cross", "done", "down", *["down"] * (long // 6), *["right"] * (long % 6), "cross", "done"]
    kept = []
    for _ in range(2):  # The second time goes on with what is missing.
        console.run(*page, "square", "cross", "frames:900", "circle", "done", "cross", "done")
        lists = json.loads((console.own / "playlists.json").read_text())["playlists"]
        songs = [line.split(" | ")[2] for line in console.run("library").splitlines()]
        assert len(lists) == 1 and len(songs) > len(kept) and songs[:len(kept)] == kept and lists[0]["maps"] == songs
        packs = reader(console)[3]
        assert packs[0][1] == lists[0]["name"] and len(reader(console)[0]) == len(songs)
        kept = songs
    console.run(*page, "square", "circle", "circle", "done", "r1", "done")  # Not now, and back.
    assert [line.split(" | ")[2] for line in console.run("library").splitlines()] == kept


RELEASES = "https://github.com/Wkrotik/OrBeats/releases/"
MANIFEST = RELEASES + "latest/download/release-manifest.json"
UPDATES = ["ui", "done", "r1", "r1", "done", "r1", "down", "down"]


def plugin_release(console, reply, version="9.9.9", damage=False):
    """Only the plugin tag has an asset. The Manager hasn't changed."""
    manager = console.setup()["bundled"]
    original = (APP / "build/assets/orbeats.prx").read_bytes()
    plugin = original.replace(b"=== OrBeats v" + manager.encode(), b"=== OrBeats v" + version.encode().ljust(len(manager)))
    assert plugin != original and len(plugin) == len(original)
    if damage:
        plugin = plugin.replace(b"ORB_MODS_V2", b"ORB_MODS_V0")
    manifest = {"schema": 2, "app": {"version": manager}, "plugin": {"version": version, "bytes": len(plugin), "sha256": hashlib.sha256(plugin).hexdigest()}}
    reply(MANIFEST, manifest)
    reply(RELEASES + "download/v" + version + "/orbeats.prx", plugin)
    return manifest, plugin


def test_independent_updates(console, reply):
    """The Mods page is already loaded when Settings installs a plugin newer than Manager."""
    manager = console.setup("plugin")["installed"]
    old = console.plugin.read_bytes()
    mod_repository(console)
    console.run("add-mod", "sample")
    ini = console.ini.read_bytes()
    options = console.own / "chosen/mod-sample.txt"
    options.parent.mkdir(exist_ok=True)
    options.write_bytes(b"keep 1\n")
    mod_repository(console, version="1.10.0", orbeats="9.9.9")
    console.run("add-mod", "sample", fails="needs OrBeats 9.9.9")
    assert "sample | Sample | 1.10.0 | 0" in console.run("find-mods")
    _, plugin = plugin_release(console, reply)
    news = console.own / "updates.json"
    news.write_text(json.dumps({"checked": int(time.time()), "app": manager}))  # Manual check, not startup.
    console.run(*UPDATES, "cross", "done", "cross", "done", "r1", "r1", "done", "r2", "cross", "cross", "done")
    assert console.setup()["installed"] == "9.9.9" and console.setup()["bundled"] == manager
    assert console.plugin.read_bytes() == plugin and (console.own / "previous-orbeats.prx").read_bytes() == old
    assert (console.own / "mods/sample.prx").read_bytes() == b"mod 1.10.0"
    assert options.read_bytes() == b"keep 1\n" and console.ini.read_bytes() == ini
    assert not console.setup("plugin")["offer"] and console.plugin.read_bytes() == plugin
    mod_repository(console, version="1.9.0")
    console.run("add-mod", "sample", fails="no newer version")
    assert console.run("mods") == "sample | Sample | 1.10.0\n"


def test_combined_release_with_older_manager(console, reply):
    manager = console.setup("plugin")["installed"]
    manifest, plugin = plugin_release(console, reply)
    reply(MANIFEST, manifest | {"app": {"version": "9.9.9"}})
    # Dismiss the Manager notice; the plugin offer still works on its own.
    console.run("ui", "done", "frames:70", "cross", *UPDATES[2:], "cross", "done")
    assert console.plugin.read_bytes() == plugin and console.setup()["bundled"] == manager
    assert json.loads((console.own / "updates.json").read_text())["told"] == "9.9.9"
    reply(MANIFEST, manifest | {"app": {"version": "9.10.0"}})
    assert not console.setup("latest")["offer"]  # Manager-only change.


def test_plugin_news_and_stale_offer(console, reply):
    console.setup("plugin")
    original = console.plugin.read_bytes()
    plugin_release(console, reply)
    console.run("ui", "done")  # Background discovery never writes a plugin.
    assert json.loads((console.own / "updates.json").read_text())["plugin"] == "9.9.9"
    assert console.plugin.read_bytes() == original
    _, newer = plugin_release(console, reply, "9.10.0")
    console.run(*UPDATES, "cross", "done")  # Never install a different version than the one offered.
    assert console.plugin.read_bytes() == original and not (console.own / "previous-orbeats.prx").exists()
    console.run(*UPDATES, "cross", "done", "circle", "cross", "done", "cross", "done")
    assert console.plugin.read_bytes() == newer


def test_rejected_plugin_updates(console, reply):
    console.setup("plugin")
    manifest, plugin = plugin_release(console, reply)
    row = manifest["plugin"]
    for change in ({"version": "../other"}, {"version": "9.9"}, {"version": "1.2.3.4"}, {"sha256": "x" * 64}, {"bytes": 2_000_001}):
        reply(MANIFEST, manifest | {"plugin": row | change})
        console.run("setup", "latest", fails="manifest is invalid")
    reply(MANIFEST, {"schema": 1})
    assert not console.setup("latest")["offer"]
    reply(MANIFEST, manifest | {"schema": 3})
    console.run("setup", "latest", fails="newer app")
    for change in ({"sha256": "0" * 64}, {"bytes": len(plugin) - 1}):
        reply(MANIFEST, manifest | {"plugin": row | change})
        before = console.files()
        console.run("setup", "latest", "plugin", fails="checksum")
        assert console.files() == before
    # Even a correctly hashed compatible plugin must match the advertised banner.
    reply(MANIFEST, manifest | {"plugin": row | {"version": "9.9.8"}})
    reply(RELEASES + "download/v9.9.8/orbeats.prx", plugin)
    before = console.files()
    console.run("setup", "latest", "plugin", fails="unexpected version")
    assert console.files() == before
    _, incompatible = plugin_release(console, reply, damage=True)
    before = console.files()
    console.run("setup", "latest", "plugin", fails="unexpected version")
    assert console.files() == before
    console.plugin.write_bytes(incompatible)
    console.run("setup", "plugin", fails="installed plugin is newer")
    assert console.plugin.read_bytes() == incompatible


def test_rejected_mod_updates(console, reply):
    console.setup("plugin")
    mod_repository(console)
    console.run("add-mod", "sample")
    row = mod_repository(console, version="1.1.0")
    for change in ({"version": "2.0"}, {"orbeats": "bad"}, {"orbeats": 0}, {"game": "another game"}, {"file": "dist/%2e%2e/sample.prx"}):
        (console.root / "data/repo/index.json").write_text(json.dumps({"schema": 1, "mods": [row | change]}))
        assert not console.run("find-mods")
    mod_repository(console, version="1.1.0", sha256="0" * 64)
    before = console.files()
    console.run("add-mod", "sample", fails="checksum")
    assert console.files() == before


@online
def test_news(console):
    """A newer version is announced once, and it asks GitHub about once a day."""
    console.setup("plugin")
    file = console.own / "updates.json"
    console.run("ui", "done")
    first = json.loads(file.read_text())
    assert abs(first["checked"] - time.time()) < 100 and not first["told"]
    file.write_text(json.dumps(first | {"app": "99.0.0"}))
    console.run("ui", "frames:5", "done", "frames:70", "cross", "frames:5", "r1", "done")  # The first press only closes the message.
    assert json.loads(file.read_text()) == first | {"app": "99.0.0", "told": "99.0.0"}
    file.write_text("{damaged")
    console.run("ui", "done")
    assert json.loads(file.read_text())["told"] == ""
    file.write_text(json.dumps(first | {"checked": 5, "app": "0.0.1"}))
    console.run("ui", "done")
    assert json.loads(file.read_text())["checked"] >= first["checked"] and not json.loads(file.read_text())["told"]


@online
def test_live_checks(console):
    fits = [json.loads(line)["fit"] for line in console.run("check", "1a0ba", "56ad9").splitlines()]
    assert fits == ["exact", "changed"]
    console.setup("latest")
