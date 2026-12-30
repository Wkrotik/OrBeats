"""The plugin's code on this computer, against stand-ins for the console and for the game's objects. No console, no network."""
import collections
import hashlib
import json
import os
import random
import re
import shutil
import struct
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import pytest

from conftest import MODS, NATIVE, PLUGIN, SONGS

DATA = Path(__file__).parent / "data"


# ---- Songs -------------------------------------------------------------------------------------------
@pytest.mark.parametrize("name", ["additive_menu_files", "additive_menu_media", "additive_media_loader", "additive_module_symbols", "additive_song_packs", "bundle_check", "routes", "song_tab", "playlists", "verified_files"])
def test_songs(run, name):
    assert b"pass" in run(name).stdout


def test_a_pack_must_be_published_as_an_object_and_not_as_a_pointer_to_it(tmp_path):
    """This mistake once crashed the real game. The stand-in must refuse it."""
    good = "a.field_set_value(model, mf[i], prepared[i]);"
    for header in (SONGS / "songs").glob("additive_*.h"):
        text = header.read_text()
        assert header.name != "additive_song_packs.h" or text.count(good) == 1
        (tmp_path / header.name).write_text(text.replace(good, good.replace("prepared", "&prepared")))
    subprocess.run(["clang++", "-std=c++17", "-I" + str(tmp_path), "-I" + str(SONGS / "songs"), "-I" + str(NATIVE), NATIVE / "additive_song_packs_test.cpp", "-o", tmp_path / "test"], check=True)
    result = subprocess.run(["sh", "-c", "ulimit -c 0; exec ./test"], cwd=tmp_path, capture_output=True, text=True)
    assert result.returncode and "reference field requires managed object" in result.stderr


def fnv(data):
    value = 14695981039346656037
    for byte in data:
        value = ((value ^ byte) * 1099511628211) & ((1 << 64) - 1)
    return value


def test_song_list(run, tmp_path):
    raw = (DATA / "library.bin").read_bytes()
    run("library_load", DATA / "library.bin")

    def read(data, valid):
        (tmp_path / "library.bin").write_bytes(data)
        return run("read_library", tmp_path / "library.bin", "1" if valid else "0").stdout.decode()

    text = read(raw, True)
    assert text.count(".bundle") == 3 and "Café 🎵" in text and "environment=TimbalandEnvironment" in text and "modes=" in text
    for bad in (raw[:-1], raw + b"x", raw[:16] + b"BAD!" + raw[20:], bytes(30), raw[:8]):
        read(bad, False)

    def resealed(body):
        return raw[:8] + struct.pack("<IQ", len(body), fnv(body)) + body

    read(resealed(raw[20:]), True)
    read(resealed(struct.pack("<I", 9) + raw[24:]), False)  # Right checksum, wrong content.
    read(resealed(raw[20:].replace("Café".encode(), b"Caf\xc0\x80")), False)


# ---- Start and settings ---------------------------------------------------------------------------------
@pytest.mark.parametrize("scenario", ["no-mods", "usual", "no-space"])
def test_start(run, tmp_path, scenario):
    run("start", scenario, tmp_path)


def plugin_runner(tmp_path_factory):
    program = tmp_path_factory.getbasetemp() / "run_plugin"
    if not program.exists():
        subprocess.run(["clang++", "-std=c++17", "-O1", "-g", "-Wall", "-Werror", "-mstackrealign", f"-I{PLUGIN}/include", f"-I{SONGS}/songs", f"-I{NATIVE}/sdk",
                        PLUGIN / "tests/run_plugin.cpp", "-o", program, "-lpthread", "-ldl"], check=True)
    return program


@pytest.fixture(scope="session")
def repository_mods(tmp_path_factory):
    """SongCore and the mods for maps from the mod repository, built from their source: name -> .elf file."""
    if not (MODS / "map-mods").exists() or not (PLUGIN.parent / ".tools/openorbis").exists():
        pytest.skip("needs the mod repository and the toolkit")
    sys.path[:0] = [str(MODS), str(MODS / "map-mods")]
    import build
    work, names = tmp_path_factory.mktemp("built"), ("songcore", "mod-settings", "custom-models", "noodle-extensions", "chroma", "mapping-extensions")
    with ThreadPoolExecutor() as pool:
        list(pool.map(lambda name: build.build(MODS / "mods" / name, json.loads((MODS / f"mods/{name}/mod.json").read_text()), work / f"{name}.prx", work), names))
    return {name: work / f"{name}.elf" for name in names}


def any_mod(game):
    """OrBeats only looks whether there are mods. GoldHEN has loaded them."""
    (game / "mods").mkdir(parents=True, exist_ok=True)
    (game / "mods/any.prx").write_text("")


@pytest.fixture
def with_songs(tmp_path, tmp_path_factory, repository_mods):
    """The end of a command line for run_plugin: SongCore is there, too, and no function has a name."""
    empty = tmp_path / "nothing"
    empty.write_text("")
    any_mod(tmp_path / "data/orbeats")
    return [empty, empty, repository_mods["songcore"]]


@pytest.mark.parametrize("stack", ["shifted", "straight"])
@pytest.mark.parametrize("songs", [False, True], ids=["empty", "songs"])
def test_finished_plugin(tmp_path, tmp_path_factory, with_songs, songs, stack):
    """What the compiler and the linker made of it, started as on the PS4. Needs the toolkit, and the app's command-line tool to install a song."""
    plugin, tool = PLUGIN / "build/orbeats.elf", PLUGIN.parent / "app/build/host/orbtool"
    if not plugin.exists() or songs and not tool.exists():
        pytest.skip("not built")
    program = plugin_runner(tmp_path_factory)
    (tmp_path / "data/orbeats/songs").mkdir(parents=True, exist_ok=True)  # The app's setup creates it.
    if songs:
        subprocess.run([tool, "install", PLUGIN.parent / "app/tests/sample-map"], check=True, capture_output=True, env={**os.environ, "ORBEATS_ROOT": str(tmp_path)})
    done = subprocess.run([program, plugin, tmp_path, stack, *with_songs], capture_output=True, text=True, timeout=30)
    assert done.returncode == 0, done.stderr
    if songs:
        log = (tmp_path / "data/orbeats/logs/game.txt").read_text()
        assert "exact OWN-ID-only routes armed" in log, log
    assert done.stderr.count(" hooked") == 4 and "no stand-in" not in done.stderr, done.stderr
    game = tmp_path / "data/orbeats"
    if songs:  # Every song file is read once. After that, only the ones that changed.
        assert "[game] song files read: 1\n" in done.stderr
        reads = lambda: re.search(r"song files read: (\d+)", subprocess.run([program, plugin, tmp_path, stack, *with_songs], capture_output=True, text=True, timeout=30, check=True).stderr)[1]
        assert reads() == "0"
        bundle = next((game / "songs").glob("*.bundle"))
        os.utime(bundle)
        assert reads() == "1" and reads() == "0"
        (game / "songs/verified.bin").write_bytes(b"ORBSEEN1 damaged")
        assert reads() == "1"
        bundle.write_bytes(bundle.read_bytes()[:-1] + b"x")
        refused = subprocess.run([program, plugin, tmp_path, stack, *with_songs], capture_output=True, text=True, timeout=30)
        assert "is damaged and left out" in refused.stderr and "is damaged and left out" in (game / "logs/game.txt").read_text() and refused.stderr.count(" hooked") == 4  # A song can be installed while the game runs.
        return
    log = (game / "logs/game.txt").read_text()
    assert "no songs installed" in log and "packs besides" not in log and "registered" not in log


def song_list(folder, count):
    """The files of many songs, as the app writes them, with a few bytes in place of each song."""
    folder.mkdir(parents=True)
    text = lambda s: struct.pack("<I", len(s)) + s.encode()
    body = struct.pack("<I", count)
    for n in range(count):
        song, name = b"song %d" % n, f"bsd_additive_{n:024x}"
        (folder / f"{name}.bundle").write_bytes(song)
        body += text(name) + text("T" * 255) + text("A" * 255) + text(hashlib.sha256(song).hexdigest()) + struct.pack("<IQfffI", len(song), fnv(song), 120, 100, 10, 31)
        body += struct.pack("<IIIff", 10, 0, 0, 10, 0) * 5 + struct.pack("<IQIQ", 1000, 1, 1000, 1) + text("BigMirrorEnvironment")
        body += struct.pack("<ff", -14, 0) + (struct.pack("<I", 511) + struct.pack("<ffff", 1, 0, 0, 1) * 9) * 5
        body += struct.pack("<I", 15) + (struct.pack("<I", 31) + struct.pack("<IIIff", 10, 0, 0, 10, 0) * 5) * 4 + struct.pack("<I", 0)
    (folder / "library.bin").write_bytes(b"BSDALIB5" + struct.pack("<IQ", len(body), fnv(body)) + body)


@pytest.mark.parametrize("stack", ["shifted", "straight"])
@pytest.mark.parametrize("mods", [False, True], ids=["no mods", "without SongCore"])
def test_songs_need_their_mod(tmp_path, tmp_path_factory, mods, stack):
    """The plugin alone does not read, check or add a single song. Without any mod it does not touch the game at all."""
    plugin, game = PLUGIN / "build/orbeats.elf", tmp_path / "data/orbeats"
    if not plugin.exists():
        pytest.skip("not built")
    song_list(game / "songs", 3)
    (tmp_path / "nothing").write_text("")
    if mods:
        any_mod(game)
    done = subprocess.run([plugin_runner(tmp_path_factory), plugin, tmp_path, stack, *[tmp_path / "nothing"] * 2], capture_output=True, text=True, timeout=30)
    log = (game / "logs/game.txt").read_text()
    assert done.returncode == 0 and "song files read: 0\n" in done.stderr and done.stderr.count(" hooked") == mods, done.stderr + log
    assert ("no mod for songs is installed" if mods else "no mods are installed: the game stays as it is\n") in log and "[TAB]" not in log and not (game / "songs/verified.bin").exists()


def test_finished_plugin_with_a_full_library(tmp_path, tmp_path_factory, with_songs):
    """As many and as large entries as the format allows. Then one song is damaged and one is missing."""
    plugin, game = PLUGIN / "build/orbeats.elf", tmp_path / "data/orbeats"
    if not plugin.exists():
        pytest.skip("not built")

    def start():
        done = subprocess.run([plugin_runner(tmp_path_factory), plugin, tmp_path, "shifted", *with_songs], capture_output=True, text=True, timeout=30)
        assert done.returncode == 0 and "no stand-in" not in done.stderr, done.stderr
        return int(re.search(r"song files read: (\d+)", done.stderr)[1]), done.stderr.count(" hooked"), done.stderr

    song_list(game / "songs", 500)
    assert start()[:2] == (500, 4)
    assert start()[:2] == (0, 4)
    (game / f"songs/bsd_additive_{7:024x}.bundle").write_bytes(b"x")
    (game / f"songs/bsd_additive_{499:024x}.bundle").unlink()
    read, hooked, said = start()
    assert (read, hooked) == (2, 4) and "2 songs are damaged and left out" in said
    shutil.rmtree(game / "songs")
    song_list(game / "songs", 501)  # No app writes that.
    assert start()[:2] == (0, 4) and "invalid/unreadable manifest" in (game / "logs/game.txt").read_text()


# ---- Mods -----------------------------------------------------------------------------------------------
def modded_map(folder):
    """The sample map, with an Expert+ that needs the plugin's mods and an Easy that does not."""
    shutil.copytree(PLUGIN.parent / "app/tests/sample-map", folder)
    info = json.loads((folder / "Info.dat").read_text())
    info["_difficultyBeatmapSets"][0]["_difficultyBeatmaps"][1]["_customData"] = {"_requirements": ["Noodle Extensions", "Mapping Extensions"], "_suggestions": ["Chroma"]}
    (folder / "Info.dat").write_text(json.dumps(info))
    shutil.copyfile(DATA / "mods-v3.dat", folder / "ExpertPlus.dat")
    return folder


MAP_MODS = {"all": ["noodle-extensions", "chroma", "mapping-extensions"], "without chroma": ["mapping-extensions", "noodle-extensions"], "only noodle": ["noodle-extensions"], "none": [],
            "other game": ["noodle-extensions", "chroma", "mapping-extensions"], "no songs that need them": ["chroma"]}


@pytest.mark.parametrize("stack", ["shifted", "straight"])
@pytest.mark.parametrize("case", MAP_MODS)
def test_finished_plugin_with_mods_for_maps(tmp_path, tmp_path_factory, repository_mods, case, stack):
    plugin, tool = PLUGIN / "build/orbeats.elf", PLUGIN.parent / "app/build/host/orbtool"
    if not plugin.exists() or not tool.exists():
        pytest.skip("not built")
    game = tmp_path / "data/orbeats"
    (game / "songs").mkdir(parents=True), any_mod(game)
    maps = [PLUGIN.parent / "app/tests/sample-map"] + ([modded_map(tmp_path / "modded")] if case != "no songs that need them" else [])
    subprocess.run([tool, "install", *maps], check=True, capture_output=True, env={**os.environ, "ORBEATS_ROOT": str(tmp_path), "ORBEATS_MODS": "7"})
    from known import stand_in  # Of the mod repository; repository_mods has made it importable.
    names, functions = stand_in(change_last=case == "other game")
    (tmp_path / "functions").write_text(functions), (tmp_path / "names").write_text(names)
    done = subprocess.run([plugin_runner(tmp_path_factory), plugin, tmp_path, stack, tmp_path / "functions", tmp_path / "names", *(repository_mods[name] for name in ["songcore", *MAP_MODS[case]])],
                          capture_output=True, text=True, timeout=30)
    log = (game / "logs/game.txt").read_text()
    assert done.returncode == 0 and "no stand-in" not in done.stderr, done.stderr + log
    on = case not in ("none", "other game")
    assert f"mods: {41 * on} functions, {41 * on} of them reached" in done.stderr, done.stderr + log
    assert log.count("41 functions hooked") == on and ("exact OWN-ID-only routes armed" in log), log
    left_out = {"only noodle": "Install Mapping Extensions", "none": "Install Noodle Extensions and Mapping Extensions", "other game": "Install Noodle Extensions and Mapping Extensions"}.get(case)
    assert ("1 song needs a mod and was left out" in log) == bool(left_out) and (not left_out or left_out in log), log


def test_mods(run, tmp_path):
    """Everything that the mod code reads from a chart, also with random damage."""
    charts = []
    for version in ("2", "3"):
        text = (DATA / f"mods-v{version}.dat").read_text()
        mark = '{"_version":"2.2.0","orbeatsMods":"NMC",' if version == "2" else '{"version":"3.2.0","orbeatsMods":"NMC",'
        charts.append(tmp_path / f"v{version}.dat")
        charts[-1].write_text(mark + text.split(",", 1)[1])
    lines = run("mods", "1000", *charts).stdout.decode().splitlines()
    assert [line.split("\t")[1:3] + line.split("\t")[4:] for line in lines[:2]] == [["v2", "13", "read"], ["v3", "17", "read"]] and lines[2].startswith("pass"), lines


PARTS = [MODS / f"mods/{name}/mod.c" for name in ("mod-settings", "custom-models")] + [MODS / f"sdk/orbeats_{name}.h" for name in ("ui", "panel")]  # Parts of the plugin until 0.23.0, and what they share with other mods.


def addon_names(path):
    """The game's methods that the plugin and these two mods look up, for run_plugin."""
    lines = set()
    for file in [*(PLUGIN / "addons").glob("*.c"), *PARTS]:
        lines |= set(re.findall(r'(?:X\(\w+, |bs_hook\(|bs_method\()"([^"]+)", "([^"]+)", (\d+)', file.read_text()))
    path.write_text("".join(" ".join(line) + "\n" for line in sorted(lines)))
    return path


@pytest.mark.parametrize("stack", ["shifted", "straight"])
@pytest.mark.parametrize("case", ["both", "with songs", "only settings", "only models", "neither", "other game"])
def test_finished_plugin_with_settings_and_models(tmp_path, tmp_path_factory, repository_mods, case, stack):
    """Each can be installed without the other."""
    plugin, tool = PLUGIN / "build/orbeats.elf", PLUGIN.parent / "app/build/host/orbtool"
    if not plugin.exists() or not tool.exists():
        pytest.skip("not built")
    game = tmp_path / "data/orbeats"
    (game / "songs").mkdir(parents=True), any_mod(game)
    if case == "with songs":
        subprocess.run([tool, "install", PLUGIN.parent / "app/tests/sample-map"], check=True, capture_output=True, env={**os.environ, "ORBEATS_ROOT": str(tmp_path)})
    (tmp_path / "functions").write_text("")
    names = addon_names(tmp_path / "names")
    if case == "other game":  # Only what custom models need is missing.
        names.write_text(names.read_text().replace("SaberModelController Init 3\n", ""))
    mods = {"with songs": ["songcore", "mod-settings", "custom-models"], "only settings": ["mod-settings"], "only models": ["custom-models"], "neither": []}.get(case, ["mod-settings", "custom-models"])
    done = subprocess.run([plugin_runner(tmp_path_factory), plugin, tmp_path, stack, tmp_path / "functions", names, *(repository_mods[m] for m in mods)], capture_output=True, text=True, timeout=30,
                          env={**os.environ, "ONLY_START": "1"})
    log = (game / "logs/game.txt").read_text()
    assert done.returncode == 0 and "no stand-in" not in done.stderr, done.stderr + log
    assert "[UNITY] main-thread errors enabled" in log
    hooks = {"only settings": 8, "only models": 7, "neither": 1, "other game": 8}.get(case, 14)
    assert f"add-ons: {hooks} functions, TV screen 0\n" in done.stderr, done.stderr + log
    assert ("Turned off: Custom Models." in done.stderr) == (case == "other game")


def build_mod(folder, number):
    """A mod as the mod repository builds it. Its .elf file."""
    sdk, obj, elf = PLUGIN.parent / ".tools/openorbis/OpenOrbis/PS4Toolchain", folder / f"mod{number}.o", folder / f"mod{number}.elf"
    if not sdk.exists():
        pytest.skip("needs the toolkit")
    subprocess.run(["clang", "--target=x86_64-pc-freebsd12-elf", "-mstackrealign", "-fPIC", "-O2", "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-fvisibility=hidden", "-isysroot", sdk, "-isystem",
                    sdk / "include", "-I", PLUGIN / "include", f"-DNUMBER={number}", '-DMOD_VERSION="1.2.3"', "-c", DATA / "sample_mod.c", "-o", obj], check=True)
    subprocess.run(["ld.lld", "-m", "elf_x86_64", "-pie", "-e", "_init", "--script", PLUGIN / "link.x", "--eh-frame-hdr", f"-L{sdk}/lib", sdk / "lib/crtprx.o", obj, "-lSceLibcInternal", "-lkernel",
                    "-o", elf], check=True)
    return elf


@pytest.mark.parametrize("own", [None, False, True], ids=["no user service", "new profile", "profile"])
def test_finished_plugin_with_separate_mods(tmp_path, tmp_path_factory, own):
    """Three mods hook the same method: two run one after the other, and the third one, which does not fit, leaves no trace."""
    plugin = PLUGIN / "build/orbeats.elf"
    if not plugin.exists():
        pytest.skip("not built")
    game = tmp_path / "data/orbeats"
    (game / "mods").mkdir(parents=True), (game / "chosen").mkdir()
    (game / "mods/sample-1.prx").write_text("")  # GoldHEN has loaded it. OrBeats only looks whether there are any.
    (game / "chosen/mod-sample-1.txt").write_text("loud 1\nsize 2\nshift 39\npaint 1122867\n")
    (game / "chosen/mod-sample-2.txt").write_text("size 7\nloud -1\nshift 81\npaint 16777216\nnothing 1\n\n1\nloud")  # Damaged: the defaults stay.
    custom = game / "chosen/mod-sample-4.txt"
    custom.write_text("shared")
    if own:
        (game / "chosen/10000001").mkdir(), (game / "chosen/10000001/mod-sample-1.txt").write_text("size 0\n")
        (game / "chosen/10000001" / custom.name).write_text("own")
    env = os.environ | ({} if own is None else {"ORBEATS_PLAYER": str(0x10000001)})
    (tmp_path / "functions").write_text("")
    names = addon_names(tmp_path / "names")
    with names.open("a") as file:
        file.write("BombExplosionEffect SpawnExplosion 1\n")
    mods = [build_mod(tmp_path, n) for n in (1, 2, 3, 4)]
    done = subprocess.run([plugin_runner(tmp_path_factory), plugin, tmp_path, "shifted", tmp_path / "functions", names, *mods], capture_output=True, text=True, timeout=30, env=env)
    log = (game / "logs/game.txt").read_text()
    assert done.returncode == 0 and "no stand-in" not in done.stderr, done.stderr + log
    assert "[game] hooks of mods: 1\n" in done.stderr and "Turned off: Sample 3." in done.stderr, done.stderr + log
    said = [line.split("] ", 1)[1] for line in log.splitlines() if "explosion" in line]
    assert said == ["[sample-2] explosion at 1 0 1, loud 0, size Medium", f"[sample-1] explosion at 1 0 1, loud {0 if own else 1}, size {'Small' if own else 'Large'}"] * 3, log
    assert "[sample-2] shift 0.0, paint FF8800" in log and f"[sample-1] shift {'0.0, paint FF8800' if own else '-0.5, paint 112233'}" in log, log
    assert ("[OPTIONS] using PS4 profile" if own is not None else "[OPTIONS] shared by all profiles") in log
    assert ("[sample-4] own" if own else "[sample-4] shared") in log
    assert custom.read_text() == ("new" if own is None else "shared")
    if own is not None:
        assert (game / "chosen/10000001" / custom.name).read_text() == "new"


# ---- Add-ons inside the game ------------------------------------------------------------------------------
def with_motion(data, effects, hand):
    """Adds a part that goes up and down with another one on it that turns, and particles with trails on both (bsm.h of Custom Models)."""
    meshes, = struct.unpack_from("<I", data, 20)
    mesh_hands, at = [], 156
    for _ in range(struct.unpack_from("<I", data, 12)[0]):
        at += 4 + (struct.unpack_from("<I", data, at)[0] + 3) // 4 * 4
    at += 36 * struct.unpack_from("<I", data, 16)[0]
    for _ in range(meshes):
        mesh_hand, _, points, corners = struct.unpack_from("<4I", data, at)
        mesh_hands.append(mesh_hand)
        at += 16 + points * 24 + corners * 4
    nodes = struct.pack("<iIIIIf", -1, hand, 0, 3, 1, 0.5) + struct.pack("<iIIIIf", 0, hand, 3, 2, 2, 0.3)
    keys = [(0, y, 0, 0, 0, 0, 1, 1, 1, 1) for y in (0, 0.2, 0)] + [(0, 0, 0.1, 0, 0, 0, 1, 1, 1, 1), (0, 0, 0.1, 0, 0.6, 0, 0.8, 1, 0, 1)]
    one = [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0]
    emitters = b"".join(struct.pack("<3i7I", node, mat, trail, hand, 6 + node, node % 8, look, look % 3, 20, 1) + struct.pack(
        "<319f", *one, *one, 1, 0.1, 1, 6, 0.3, 0.2, 0.05, 1, 0, 30, 5, 0.5, 5, 2, 0.1, *[0] * 12, 0.3, 0.6, 0.5, 1, 0.02, 0.05, 0, 3, -1, 1, 0, 0.1, *[1] * 8, *[1] * 64, *[1] * 16, *[0.1] * 48,
        0, 0, 1, 0.1, 0, 1, 0, 2, 0.5, 0.2, 1, 0.1, 2, 2, 0, 3, 1, 2, 0.1, 0.5, *[0.01] * 20, *[1] * 80) + struct.pack("<I", 1) for node, mat, trail, look in ((1, 0, 0, 0), (0, 0, -1, 1), (0, -1, 0, 5)))
    return data + (b"" if effects else bytes(4)) + struct.pack("<3I", 2, 3, len(keys)) + nodes + b"".join(struct.pack("<i", 1 if h == hand else -1) for h in mesh_hands) + emitters + b"".join(struct.pack("<10f", *k) for k in keys)


def notes_model():
    """Notes with a left arrow of one mesh, a right one of two, a left dot of three and a bomb of four."""
    hands = [1] + [2] * 2 + [3] * 3 + [9] * 4
    mesh = struct.pack("<9f6f12B3i", 0, 0, 0, 1, 0, 0, 0, 1, 0, *[0] * 6, *[255] * 12, 0, 1, 2)
    return b"BSM2" + struct.pack("<5If", 3, 1, 0, 1, len(hands), 0.5) + bytes(128) + struct.pack("<IiII5f", 1, -1, 1, 0, 0.5, 1, 1, 1, 1) + b"".join(struct.pack("<4I", hand, 0, 3, 3) + mesh for hand in hands)


@pytest.fixture(scope="session")
def models(tmp_path_factory):
    """A small stage and a saber with effects, both with moving parts and particles, a character, and notes."""
    folder = tmp_path_factory.mktemp("models")
    for kind, name in (("stage", "test"), ("saber", "test-fx"), ("character", "test-body")):
        data = (DATA / f"models/{kind}.bsm").read_bytes()
        (folder / f"{name}.bsm").write_bytes(data if kind == "character" else with_motion(data, kind == "saber", 0))
    (folder / "test-notes.bsm").write_bytes(notes_model())
    return [folder / "test.bsm", folder / "test-fx.bsm", folder / "test-body.bsm", folder / "test-notes.bsm"]


@pytest.mark.parametrize("name", ["crash", "fx", "motion"])
def test_addon_parts(run, name):
    assert b"all good" in run("addon_" + name).stdout


@pytest.mark.parametrize("name", ["base", "files"])
def test_addon_files_and_hooks(run, tmp_path, name):
    assert b"pass" in run("addon_" + name, tmp_path).stdout


def test_models(run, models):
    """Also cut off at every place, and with thousands of kinds of damage."""
    assert b"all good" in run("addon_bsm", *models).stdout and b"all good" in run("addon_body", models[2]).stdout


def with_models(root, models):
    for file, folder in zip(models, ("stages", "sabers", "characters", "notes")):
        (root / "data/orbeats/models" / folder).mkdir(parents=True)
        shutil.copy(file, root / "data/orbeats/models" / folder)
    return root


@pytest.mark.parametrize("case", ["1500 7", "1500 8", "1500 9", "other-game", "taken", "map-order", "songcore", "room"])
@pytest.mark.parametrize("player", [None, "268435457"], ids=["shared", "profile"])
def test_addons_in_the_game(run, models, tmp_path, monkeypatch, case, player):
    if player:
        monkeypatch.setitem(run.env, "ORBEATS_PLAYER", player)
    assert b"pass" in run("addons_game", with_models(tmp_path, models), *case.split(), leaks=False).stdout
    if player:  # Nothing is written for everyone.
        assert [p.name for p in (tmp_path / "data/orbeats/chosen").iterdir()] in ([], ["10000001"])


def test_choices_of_two_profiles(run, models, tmp_path, monkeypatch):
    """Also of a mod that knows nothing of profiles and has a file of its own, as the TV Camera has."""
    chosen = with_models(tmp_path, models) / "data/orbeats/chosen"
    chosen.mkdir()

    def play(player):
        monkeypatch.setitem(run.env, "ORBEATS_PLAYER", str(player))
        return dict(line.split(": ") for line in run("addons_game", tmp_path, "choices", leaks=False).stdout.decode().splitlines() if ": " in line and not line.startswith("pass"))
    files = lambda folder: {p.name: p.read_text() for p in folder.iterdir() if p.is_file()}
    # The camera of an older TV Camera, almost behind the player, is replaced by the new one. One that somebody has changed stays.
    camera = tmp_path / "data/orbeats/camera/Third person.json"
    camera.parent.mkdir(parents=True)
    old_camera = """{
  "type": "Positionable",
  "FOV": 60,
  "antiAliasing": 1,
  "FPSLimiter": { "fpsLimit": 30 },
  "targetPos": { "x": 0.9, "y": 2, "z": -2 },
  "targetRot": { "x": 8, "y": -15, "z": 0 },
  "MovementScript": { "scriptList": [], "fromOrigin": true, "enableInMenu": false }
}
"""
    camera.write_text(old_camera)
    (camera.parent / "First person.json").write_text(old_camera.replace("Positionable", "FirstPerson"))
    assert play(0x10000001) == {"Sabers": "Default", "Stage in songs": "Default", "Stage in the menu": "As in songs", "TV in the menu": "First person", "TV in songs": "First person", "Watch replays in": "First person"}
    assert files(chosen) == {} and '"x": 2, "y": 1.9' in camera.read_text()
    own_camera = old_camera.replace("0.9", "0.8")
    camera.write_text(own_camera)
    shutil.rmtree(chosen / "10000001")
    # What everybody had before there were profiles.
    before = {"models.txt": "test-fx\ntest\n", "mod-tv-camera.txt": "Third person\nFirst person\n", "mod-replays.txt": "view 1\n"}
    for name, text in before.items():
        (chosen / name).write_text(text)
    old = {"Sabers": "test-fx", "Stage in songs": "test", "Stage in the menu": "As in songs", "TV in the menu": "Third person", "TV in songs": "First person", "Watch replays in": "Third person"}
    new = {"Sabers": "Default", "Stage in songs": "Default", "Stage in the menu": "(Default)", "TV in the menu": "Headset view", "TV in songs": "Third person", "Watch replays in": "First person"}
    assert play(0x10000001) == old and play(0x1a2b3c4d) == old and play(0x10000001) == new
    third, second = files(chosen / "10000001"), files(chosen / "1a2b3c4d")
    assert files(chosen) == before and second != third and set(second) == {"models.txt", "stages.txt", "mod-tv-camera.txt", "mod-replays.txt"}
    # Damaged files: the shared ones for an empty file, and the defaults for one that makes no sense. The other profile keeps its own.
    (chosen / "10000001/mod-tv-camera.txt").write_text(""), (chosen / "10000001/mod-replays.txt").write_text("view 9\n\0\n"), (chosen / "10000001/models.txt").write_bytes(b"\xff" * 30)
    damaged = play(0x10000001)
    assert damaged["TV in the menu"] == "Third person" and damaged["Watch replays in"] == "First person" and damaged["Sabers"] == "Default" and files(chosen) == before
    assert play(0x1a2b3c4d) == new and files(chosen) == before
    # The PS4 doesn't say who plays: as before there were profiles.
    assert play(0) == old and files(chosen) != before and play(0) == new
    assert camera.read_text() == own_camera


def test_every_kind_of_option(run, models, tmp_path):
    """Sliders, a color and more options than fit on a page, left of the main menu and beside the songs."""
    chosen = with_models(tmp_path, models) / "data/orbeats/chosen"
    chosen.mkdir()
    (chosen / "mod-controls.txt").write_text("size 30\nshift 0\npaint 1056816\nspeed 9\ns4 0\nlast 2\n")
    assert b"pass" in run("addons_game", tmp_path, "controls", leaks=False).stdout


def test_presets_and_more_than_twelve_mods(run, models, tmp_path):
    chosen = with_models(tmp_path, models) / "data/orbeats/chosen"
    chosen.mkdir()
    (chosen / "mod-performance.txt").write_text("resolution 8\ncustom_scale 1\n")
    assert b"pass" in run("addons_game", tmp_path, "picker", leaks=False).stdout


def test_reset_defaults(run, models, tmp_path, monkeypatch):
    chosen = with_models(tmp_path, models) / "data/orbeats/chosen"
    chosen.mkdir()
    before = {"models.txt": "test-fx\ntest\n", "stages.txt": "test\ntest\n", "character.txt": "test-body\nhidden\n", "mod-sample.txt": "enabled 0\nscale 2\n"}
    for name, content in before.items():
        (chosen / name).write_text(content)
    monkeypatch.setitem(run.env, "ORBEATS_PLAYER", str(0x10000001))
    assert b"pass" in run("addons_game", tmp_path, "defaults", leaks=False).stdout
    assert {p.name: p.read_text() for p in chosen.iterdir() if p.is_file()} == before
    expected = dict.fromkeys(before, "\n\n") | {"notes.txt": "\n\n", "mod-sample.txt": "enabled 1\nscale 1\n"}
    after = {p.name: p.read_text() for p in (chosen / "10000001").iterdir()}
    options = {mod: dict(line.split() for line in after.pop(f"mod-{mod}-options.txt").splitlines()) for mod in ("custom-models", "tv-camera")}  # Beside the files of their own rows.
    assert options["tv-camera"]["height"] == "19" and options["custom-models"]["saber_long"] == "10"
    assert after == expected | {"mod-tv-camera.txt": "First person\nFirst person\n"}


def test_addons_with_damaged_files(run, models, tmp_path, monkeypatch):
    """Models, replays, camera files and choices that a crash or a bad copy left behind."""
    good = with_models(tmp_path / "good", models)
    run("addons_game", good, "300", "3", leaks=False)  # Writes the others.
    monkeypatch.setitem(run.env, "ORBEATS_PLAYER", "268435457")
    run("addons_game", good, "300", "4", "damaged", leaks=False)  # And those of a profile.
    assert len([p for p in good.rglob("*") if p.is_file()]) > 10
    for seed in range(8):
        r, root = random.Random(seed), tmp_path / str(seed)
        shutil.copytree(good, root)
        for path in sorted(p for p in root.rglob("*") if p.is_file()):
            data = bytearray(path.read_bytes())
            if r.random() < .3:
                del data[r.randrange(len(data) + 1):]
            for _ in range(r.randrange(6) if data else 0):
                data[r.randrange(min(len(data), 400) if r.random() < .7 else len(data))] = r.randrange(256)
            path.write_bytes(data)
        assert b"pass" in run("addons_game", root, "600", str(seed), "damaged", leaks=False).stdout


def test_the_game_has_every_name():
    """What the add-ons look up. The list of the game's names is made from the game, so it is not part of this repository."""
    names = PLUGIN.parent / "private/game-names.txt"
    if not names.exists():
        pytest.skip("no list of the game's names")
    have, fields, c = collections.Counter(), set(), None
    for line in names.read_text(errors="replace").splitlines():
        if line.startswith("class "):
            c = line.split()[1]
            fields.add(c)
        elif m := re.match(r"  M (0x\w+) .*?([\w.<>|]+)\((.*)\)", line):
            depth, n = 0, 1 if m[3] else 0
            for x in m[3]:
                depth += (x in "<[") - (x in ">]")
                n += x == "," and not depth
            if not re.search(r"\bT\b", line):  # The add-ons skip generic methods, too.
                have[c, m[2], n] += 1
        elif m := re.match(r"  F \w+ .* (\S+?)( static)?$", line):
            fields.add((c, m[1]))
    count = 0
    for file in [*(PLUGIN / "addons").glob("*.c"), *PARTS]:
        text = re.sub(r'\bSETUP\b(?!")', '"StandardLevelScenesTransitionSetupDataSO"', file.read_text())
        methods = re.findall(r'(?:X\(\w+, |bs_hook\(|bs_method\()"([^"]+)", "([^"]+)", (\d+)', text)
        wanted = re.findall(r'(?:X\(\w+, |bs_field\()"([^"]+)", "([^"]+)"\)', text)
        count += len(methods) + len(wanted)
        assert [x for x in methods if have[x[0], x[1], int(x[2])] != 1] == [] and [x for x in wanted if x not in fields] == []
        assert [x for x in re.findall(r'(?:X\(\w+, |bs_class\()"([^"]+)"\)', text) if x not in fields and not x.startswith("System.")] == []
    assert count > 110


def test_logo(run):
    run("logo", run.folder / "logo.png", run.folder / "logo.png.new")
    header = (PLUGIN / "include/orbeats_branding.h").read_text()
    png = bytes(int(x, 16) for x in re.findall(r"0x([0-9a-f]{2})", header))
    assert png.startswith(b"\x89PNG\r\n\x1a\n") and png.endswith(b"IEND\xaeB`\x82")


def test_version_is_in_the_changelog():
    version = (PLUGIN.parent / "VERSION").read_text().strip()
    changelogs = [(folder / "CHANGELOG.md").read_text() for folder in (PLUGIN, PLUGIN.parent / "app")]
    assert any(re.search(rf"^## {re.escape(version)}\b", text, re.M) for text in changelogs)
