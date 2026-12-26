// Chart formats 2, 3 and 4 -> what the PS4 game loads.
#pragma once
#include "rules.h"

namespace orb {

std::string versionOf(const Value& data, const char* key);

struct Tempo {
    double base;
    std::vector<double> beats{0}, seconds{0}, bpms;
    Tempo(const Value& baseBpm, const Value& events);
    double time(const Value& beat) const;
    double time(double beat) const { return time(Value(beat)); }
    double baked(double beat) const { return time(beat) * base / 60; }  // Beat at the constant base tempo.
    bool changes() const;
};

void checkBookmarks(const Value& value, bool legacy);
void checkEditorMetadata(const Value& custom);
bool isWallPlaceholder(const Value& wall);

Value v2ToV3(const Value& chart, bool allowRotations, const Value& baseBpm, int* placeholders);
Value v3ToConstantTempo(Value chart, const Value& bpm);  // Keeps every object at the same second.
void checkConstantTempo(Value& chart, double maxBeat, bool stage);  // Final check; completes missing lists.
bool hasBoxes(const Value& chart);
Value lightshowOf(const Value& chart);

// Format 4, which the game reads natively.
double checkAudioData(const Value& data);  // Returns the last beat.
bool durationMatches(const Value& data, int rate, int64_t samples);
Value resampleAudioData(const Value& data, int rate, int64_t samples, const std::string& checksum);
int64_t checkChartV4(const Value& chart, double maxBeat, double njs);  // Returns the number of notes.
bool checkLightsV4(const Value& light, double maxBeat);                // Returns whether group lights are used.
Value v4ToV3(const Value& chart, const Value& light, const Value& tempoEvents);
Value tempoEventsV4(const Value& audioData);

// Format 3 with features that need the original tempo.
Value audioDataOf(const Tempo& tempo, int64_t samples);
struct NativeChart {
    Value chart, light;
};
NativeChart v3ToV4(const Value& chart, const Value& audioData, double njs);
struct Preserved {
    int64_t notes;
    bool boxes;
};
Preserved checkPreservedV3(const Value& chart, const Value& audioData, double njs);
Value preservedLights(const Value& chart);

int64_t noteCount(const Value& chart);

}  // namespace orb
