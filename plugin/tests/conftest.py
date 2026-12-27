"""Builds the C++ test programs in native/, each once and side by side, with memory and undefined-behaviour checks."""
import os
import shutil
import subprocess
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import pytest

PLUGIN = Path(__file__).resolve().parents[1]
NATIVE = PLUGIN / "tests/native"
VERSION = (PLUGIN.parent / "VERSION").read_text().strip()
CHECKS = [f'-DPLUGIN_VERSION="v{VERSION}"', "-g", "-O1", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-fno-omit-frame-pointer", "-pthread"]
ENV = {**os.environ, "ASAN_OPTIONS": "detect_leaks=1:halt_on_error=1", "UBSAN_OPTIONS": "halt_on_error=1"}


def function(source, signature):
    """The full text of one function."""
    start = source.index(signature)
    end = source.index("{", start) + 1
    depth = 1
    while depth:
        depth += {"{": 1, "}": -1}.get(source[end], 0)
        end += 1
    return source[start:end] + "\n"


def programs():
    main = (PLUGIN / "src/main.cpp").read_text()
    logo = main[main.index("static int additive_read_menu("):main.index("static void additive_free_menu_pair")]
    src = PLUGIN / "src"
    # name -> (extra source files, functions from main.cpp that the test includes as extracted.h)
    out = {name: ([], "") for name in (
        "additive_menu_files", "additive_menu_media", "additive_media_loader", "additive_module_symbols", "additive_song_packs", "extras_health_activation",
        "extras_ui", "extras_startup", "playlists", "verified_files", "extras_promo", "health_guard", "score_source", "song_tab", "start", "read_library")}
    out["extras_worker"] = out["extras_lifecycle"] = ([src / "worker.cpp"], "")
    out["extras_scores"] = ([src / "scoresaber.cpp", "json.o"], "")
    out["extras_transport"] = ([src / "transport.cpp", src / "scoresaber.cpp", "json.o"], "")
    out["library_load"] = ([], function(main, "struct WholeFile {") + ";" + function(main, "static int additive_load_library("))
    out["bundle_check"] = ([], function(main, "static int additive_one_file_state(") + "template <typename Keep>\n" + function(main, "static void keep_songs(") + function(main, "static void leave_out_damaged_songs("))
    out["routes"] = ([], function(main, "static void* additive_probe_load(") + function(main, "static void* additive_probe_check("))
    out["logo"] = ([], logo)
    return out


class Programs:
    def __init__(self, folder):
        self.folder = folder
        subprocess.run(["clang", *CHECKS, "-DCJSON_NESTING_LIMIT=16", "-c", PLUGIN / "third_party/cjson/cJSON.c", "-o", folder / "json.o"], check=True)
        with ThreadPoolExecutor(os.cpu_count()) as pool:
            mods = pool.submit(self.build_mods)
            list(pool.map(lambda item: self.build(item[0], *item[1]), programs().items()))
            mods.result()

    def build_mods(self):  # In C, and mostly not our own code.
        subprocess.run(["clang", "-std=gnu11", *(x for x in CHECKS if x != "-Wextra"), "-Wno-unused-function", "-Wno-unused-variable", "-Wno-unused-but-set-variable",
                        "-I" + str(NATIVE / "sdk-c"), NATIVE / "mods_test.c", "-lm", "-o", self.folder / "mods"], check=True)

    def build(self, name, extra, extracted, include=()):
        folder = self.folder / (name + "-src")
        folder.mkdir()
        (folder / "extracted.h").write_text(extracted.replace("/data/GoldHEN/plugins/orbeats-logo.png", str(self.folder / "logo.png")))
        source = NATIVE / (name + ("_test.cpp" if name != "read_library" else ".cpp"))
        extra = [self.folder / x if x == "json.o" else x for x in extra]
        subprocess.run(["clang++", "-std=c++17", *CHECKS, *["-I" + str(x) for x in (*include, folder, PLUGIN / "include", NATIVE, NATIVE / "sdk")],
                        source, *extra, "-o", self.folder / name], check=True)

    def __call__(self, name, *arguments, check=True, **options):
        return subprocess.run([self.folder / name, *arguments], check=check, timeout=30, env=ENV, capture_output=True, **options)


@pytest.fixture(scope="session")
def run(tmp_path_factory):
    if not shutil.which("clang++"):
        pytest.skip("the plugin's tests need clang")
    return Programs(tmp_path_factory.mktemp("programs"))
