"""Compare songDetails() with the same SongCore source on the JSON library it was written for (RapidJSON, MIT).

python3 app/quest/customjson_parity.py /path/to/rapidjson [Info.dat ...]
Only for data that SongCore itself can read: with wrong types it stops the game, where ours goes on.
"""
import json
from pathlib import Path
import random
import subprocess
import sys
import tempfile

APP = Path(__file__).resolve().parents[1]
MAIN = r'''
#include <fstream>
#include <iostream>
#include <sstream>
#include "song_details.h"
int main(int argc, char** argv) {
    for (int i = 1; i < argc; i++) {
        std::ifstream f(argv[i], std::ios::binary);
        std::stringstream all; all << f.rdbuf();
        orb::Value info = orb::parseJson(all.str());
        std::cout << orb::writeJson(orb::songDetails(info, info.has("difficultyBeatmaps"))) << "\n";
    }
}'''
COLOURS = ['colorLeft', 'colorRight', 'envColorLeft', 'envColorRight', 'envColorWhite', 'envColorLeftBoost', 'envColorRightBoost', 'envColorWhiteBoost', 'obstacleColor']
rng = random.Random(1408)


def text():
    return rng.choice(['', 'Chroma', 'Übung ☂', '難しい', '🎵 beat', 'a"b\\c\n', 'Noodle Extensions'])


def custom(_):
    out = {}
    for name in ('difficultyLabel', 'environmentType'):
        if rng.random() < .6: out[_ + name] = rng.choice([text(), text(), 5, None])
    for name in ('oneSaber', 'showRotationNoteSpawnLines'):
        if rng.random() < .5: out[_ + name] = rng.choice([True, False, 1, 'true'])
    for name in ('requirements', 'suggestions', 'warnings', 'information'):
        if rng.random() < .5: out[_ + name] = rng.choice([[text(), 3, text(), None], [], {}, 'Chroma'])
    for name in COLOURS:
        if rng.random() < .4: out[_ + name] = rng.choice([{'r': rng.random(), 'g': 2, 'b': -.5}, {'r': 'x', 'a': .25}, {}, [1, 0, 0]])
    return rng.choice([out, out, out, [], None])


def people(_):
    return [{_ + k: text() for k in ('name', 'role', 'iconPath') if rng.random() < .8} for _i in range(rng.randrange(4))]


def info(v4):
    modes, diffs = ['Standard', 'OneSaber', 'Lawless', '90Degree'], ['Easy', 'Normal', 'Hard', 'Expert', 'ExpertPlus', 'Unknown']
    if v4:
        extra = {'contributors': people(''), 'characteristicData': [rng.choice([{'characteristic': rng.choice(modes), 'label': text(), 'iconPath': text()}, {'label': 'x'}, 7])
                                                                    for _i in range(rng.randrange(4))]}
        return {'version': '4.0.0', 'difficultyBeatmaps': [{'characteristic': rng.choice(modes), 'difficulty': rng.choice(diffs), 'customData': custom('')} for _i in range(rng.randrange(8))],
                'customData': rng.choice([extra, extra, None])}
    sets = [{'_beatmapCharacteristicName': rng.choice(modes), '_customData': rng.choice([{}, {'_characteristicLabel': text(), '_characteristicIconImageFilename': text()}, 4]),
             '_difficultyBeatmaps': rng.choice([None] + 6 * [[{'_difficulty': rng.choice(diffs), '_customData': custom('_')} for _i in range(rng.randrange(6))]])} for _i in range(rng.randrange(5))]
    return {'_version': '2.1.0', '_difficultyBeatmapSets': sets, '_customData': rng.choice([{'_contributors': people('_')}, {'_contributors': 1}, []])}


with tempfile.TemporaryDirectory() as folder:
    work = Path(folder)
    (work / 'main.cpp').write_text(MAIN)
    common = ['clang++', '-std=c++17', '-O1', '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-I', APP / 'core', work / 'main.cpp', APP / 'core/json.cpp', APP / 'core/song_details.cpp', '-o']
    builds = [subprocess.Popen([*common, work / 'ours']),
              subprocess.Popen([*common, work / 'theirs', '-DQUEST_RAPIDJSON', '-DRAPIDJSON_HAS_STDSTRING=1', '-isystem', Path(sys.argv[1]) / 'include'])]
    if any([b.wait() for b in builds]): raise SystemExit('no build')
    files = sys.argv[2:]
    for i in range(2000):
        files.append(work / f'{i}.dat')
        files[-1].write_text(json.dumps(info(i % 2)))
    ours, theirs = (subprocess.run([work / name, *files], check=True, capture_output=True, text=True).stdout.splitlines() for name in ('ours', 'theirs'))
    assert len(ours) == len(theirs) == len(files)
    for file, a, b in zip(files, ours, theirs):
        assert a == b, f'{file}\n{a}\n{b}'
    print(f'SongCore level details: {len(files)} infos matched, {sum(a != "{}" for a in ours)} with details')
