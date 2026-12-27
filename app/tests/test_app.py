"""The app's own steps on a fake PS4 folder: `make host`, then `pytest tests/test_app.py`.

What the app writes is read back with the plugin's own code. The songs are made from sample-map, which belongs to this project.
ORBEATS_ONLINE=1 adds the tests that ask BeatSaver and GitHub.
"""
import array, hashlib, json, os, re, shutil, struct, subprocess, time, wave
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

    def run(self, *args, fails=None, mods=False):
        env = os.environ | {"ORBEATS_ROOT": str(self.root), "ORBEATS_ASSETS": str(APP / "build/assets")} | ({"ORBEATS_MODS": "1"} if mods else {})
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
        lines = subprocess.run([out, console.additive / "library.bin", "1", console.additive], capture_output=True, text=True, check=True).stdout.splitlines()
        if raw:
            return lines
        return ([l.split()[0] for l in lines if l.startswith("bsd_additive_")], [l[6:] for l in lines if l.startswith("score=")],
                next((l[9:] for l in lines if l.startswith("settings=")), None), [l[5:].split("|") for l in lines if l.startswith("pack=")])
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
    assert reader(console)[2] == "1110101110"  # The health warning had been kept on purpose.


@pytest.mark.parametrize("before, new", [("0.6.0", b" ORB_SONGS_500"), ("0.7.0", b" ORB_ADDONS_V1")])
def test_update_from(console, reader, maps, before, new):
    """The plugin of 0.6.0 takes 64 songs only, and the one of 0.7.0 has no add-ons, so the app asks for its update first. The songs stay."""
    console.setup("plugin")
    song = console.run("install", maps[0]).split()[0]
    current = console.plugin.read_bytes()
    version = console.setup()["installed"].encode()
    older = current.replace(new, b"\0" * len(new)).replace(version + b" started", before.encode() + b" started")
    assert older != current and len(older) == len(current)
    console.plugin.write_bytes(older)
    state = console.setup()
    assert not state["ready"] and not state["fits"] and state["installed"] == before and state["offer"] == version.decode()
    assert console.setup("plugin")["ready"] and console.plugin.read_bytes() == current and reader(console)[0] == [song]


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


def fnv1a(data):
    value = 0xCBF29CE484222325
    for byte in data:
        value = (value ^ byte) * 0x100000001B3 & (1 << 64) - 1
    return value


def fill(console, count):
    """Turns a library with one song into one with `count`, all alike except for their ids."""
    library = console.additive / "library.bin"
    data = library.read_bytes()
    first = data[28:65].decode()
    assert struct.unpack_from("<I", data, 20)[0] == 1 and first.startswith("bsd_additive_")
    names = [first] + [f"bsd_additive_{n:024x}" for n in range(1, count)]
    body = struct.pack("<I", count) + b"".join(data[24:28] + name.encode() + data[65:] for name in names)
    library.write_bytes(data[:8] + struct.pack("<IQ", len(body), fnv1a(body)) + body)
    details = json.loads((console.additive / f"{first}-media/map-info.json").read_text())
    score = (console.additive / f"{first}-score-source.bin").read_bytes()
    for number, name in enumerate(names[1:], 1):
        own = score[:8] + name.encode() + score[45:-8]
        (console.additive / f"{name}-score-source.bin").write_bytes(own + struct.pack("<Q", fnv1a(own)))
        shutil.copytree(console.additive / f"{first}-media", console.additive / f"{name}-media", copy_function=os.link)
        info = console.additive / f"{name}-media/map-info.json"
        info.unlink()
        info.write_text(json.dumps(details | {"id": f"f{number:04x}"}))
        os.link(console.additive / f"{first}.bundle", console.additive / f"{name}.bundle")
    return names


def test_full_library(console, reader, maps):
    console.setup("plugin")
    console.run("install", maps[0])
    names = fill(console, 500)
    assert reader(console)[0] == names
    assert [line.split()[0] for line in console.run("library").splitlines()] == names
    assert console.run("recode", console.additive / "library.bin") == "same\n"
    before = (console.additive / "library.bin").read_bytes()
    console.run("install", maps[1], fails="can hold 500 songs")
    assert (console.additive / "library.bin").read_bytes() == before
    assert not [p for p in console.additive.iterdir() if p.name.split(".")[0].removesuffix("-media").removesuffix("-score-source") not in names + ["library"]]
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
    path = console.additive / f"{song}-media/preview.wav"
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
    """A difficulty that needs mods is left out, or kept as it was made when Mods is on."""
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
        for mods in (False, True):
            report = json.loads(console.run("convert", "-", folder, mods=mods))
            assert json.loads(console.run("check-files", folder, 12, mods=mods))["notes"] == report["changes"]
            result[name, mods] = report["changes"], "ExpertPlus" in report["stats"]
    assert result["noodle", True] == (["Uses experimental mods: Noodle Extensions, Mapping Extensions, Chroma (Expert+)"], True)
    assert result["chroma", True] == (["Removes Cinema: the background video (Expert+)", "Uses experimental mods: Chroma (Expert+)"], True)
    for case in (("noodle", False), ("vivify", False), ("vivify", True)):
        assert len(result[case][0]) == 1 and result[case][0][0].startswith("Leaves out Expert+: made for ") and not result[case][1], result[case]
    assert result["chroma", False][1] and "Removes Chroma" in result["chroma", False][0][0]

    # In the list the plugin finds which song needs what. Without such songs the list stays as it was before there were mods.
    plain = console.run("install", maps[0]).split()[0]
    before = (console.additive / "library.bin").read_bytes()
    entry["_customData"] = {"_requirements": ["Mapping Extensions"], "_suggestions": ["Chroma"]}
    (folder / "Info.dat").write_text(json.dumps(info))
    modded = console.run("install", folder, mods=True).split()[0]
    assert before[:8] == b"BSDALIB4" and (console.additive / "library.bin").read_bytes()[:8] == b"BSDALIB5"
    lines = reader(console, raw=True)
    assert [l for l in lines if l.startswith("mods=")] == ["mods=6"] and lines.index("mods=6") > next(i for i, l in enumerate(lines) if l.startswith(modded))
    assert console.run("recode", console.additive / "library.bin") == "same\n"
    console.run("remove", modded)
    assert (console.additive / "library.bin").read_bytes() == before and reader(console)[0] == [plain]


def tag(console, name, *tags):
    path = console.additive / f"{name}-media/map-info.json"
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
    assert len(set(ids)) == 4 and sorted(p.stem for p in (console.additive / "packs").iterdir()) == sorted(ids)
    own.write_text("{damaged")
    (console.own / "settings.json").write_text('{"automatic_packs": false}')
    assert packs() == [] and not list((console.additive / "packs").iterdir())
    (console.own / "settings.json").unlink()
    (console.own / "pack-pictures.json").write_text("[1]")
    assert len(packs()) == 2
    for path in (console.additive / "packs").iterdir():
        path.unlink()
    assert len(packs()) == 2  # The pictures are back.


# ---- The screens ----------------------------------------------------------------------------------------
@online
def test_selection(console, reader, maps):
    console.run("ui", "done", "cross", "done")  # A new console opens on Setup, where one press does everything.
    assert console.setup()["ready"]
    for folder in maps[:4]:
        console.run("install", folder)
    ids = reader(console)[0]
    console.run("ui", "done", "r1", "done", "square", "right", "cross", "square", "down", "cross", "cross", "done")
    assert reader(console)[0] == ids[:2]  # The newest songs come first in the library.
    console.run("ui", "done", "r1", "done", "square", "triangle", "square", "down", "cross", "right", "cross", "done")  # Cancel.
    assert reader(console)[0] == ids[:2]
    console.run("ui", "done", "r1", "done", "square", "triangle", "square", "down", "cross", "cross", "done")
    assert reader(console)[0] == []


@online
def test_settings(console, reader):
    console.setup("plugin")
    # Hide maps (off), your songs, their tab (off), packs by style (off), ScoreSaber, health warning (off), shop banner, maps with mods (on), Mods page,
    # models (off), replays, camera (on)
    steps = ["ui", "done", "r1", "r1", "cross", "down", "down", "cross", "down", "cross", "down", "down", "cross", "down", "down", "cross", "down", "down", "cross", "down", "down", "cross"]
    console.run(*steps)
    assert reader(console)[2] == "1010111011" and json.loads((console.own / "settings.json").read_text()) == {"hide_unsupported": False, "automatic_packs": False}
    console.run(*steps)
    assert reader(console)[2] == "1111101110" and json.loads((console.own / "settings.json").read_text()) == {"hide_unsupported": True, "automatic_packs": True}


@online
def test_playlists(console, reader, maps):
    console.setup("plugin")
    for folder in maps:
        console.run("install", folder)

    def packs():
        return [(name, songs.split("Sample ")[1:]) for _, name, songs in reader(console)[3]]

    library = ["ui", "done", "r1", "done"]
    # The first playlist asks for its name, then its songs are shown. The newest song comes first in the library.
    console.run(*library, "square", "right", "cross", "square", "cross", "type: Party ", "done")
    assert packs() == [("Party", ["1e ", "1d"])]
    console.run(*library, "down", "right", "right", "square", "square", "cross", "cross", "done")  # Another song into the same one.
    assert packs() == [("Party", ["1e ", "1d ", "1c"])]
    console.run(*library, "square", "square", "cross", "down", "cross", "type:Calm", "done")
    assert packs() == [("Party", ["1e ", "1d ", "1c"]), ("Calm", ["1e"])]
    console.run(*library, "triangle", "square", "square", "down", "cross", "done")  # Take the first song out of it.
    assert packs() == [("Party", ["1d ", "1c"]), ("Calm", ["1e"])]
    console.run(*library, "triangle", "square", "square", "down", "down", "cross", "type:Loud", "done")
    assert packs() == [("Loud", ["1d ", "1c"]), ("Calm", ["1e"])]
    console.run(*library, "square", "square", "circle", "circle", "triangle", "triangle", "square", "square", "down", "down", "down", "cross", "done")
    assert packs() == [("Loud", ["1d ", "1c"])] and len(reader(console)[0]) == 5  # The playlist is gone, not its song.
    console.run(*library, "triangle", "square", "triangle", "square", "down", "down", "down", "down", "cross", "cross", "done")  # Remove its songs.
    assert packs() == [] and len(reader(console)[0]) == 3 and json.loads((console.own / "playlists.json").read_text()) == {"playlists": []}


@online
def test_beatsaver_playlists(console, reader):
    console.setup("plugin")
    # Curated playlists, a long one, "Install all", and stopped after a while.
    lists = [line.rsplit(" | ", 1) for line in console.run("lists", "", 0).splitlines()[:-1]]
    long = next(i for i, (_, maps) in enumerate(lists) if int(maps.split()[0]) > 25)
    page = ["ui", "done", "square", "square", "square", "done", *["down"] * (long // 6), *["right"] * (long % 6), "cross", "done"]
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
