// What the PS4 version of Beat Saber accepts: characteristics, custom data, colours and stages.
#pragma once
#include <array>
#include <initializer_list>
#include <optional>

#include "util.h"

namespace orb {

inline constexpr const char* MODES[] = {"Standard", "OneSaber", "NoArrows", "90Degree", "360Degree", "Lawless", "Lightshow"};  // The last two come from SongCore. The game itself does not know them.
inline constexpr size_t MODE_COUNT = std::size(MODES), LIGHTSHOW = 6;
inline constexpr const char* DIFFS[] = {"Easy", "Normal", "Hard", "Expert", "ExpertPlus"};
int modeIndex(std::string_view mode);  // -1 when unknown.
int diffIndex(std::string_view difficulty);
// "Expert" for Standard, otherwise "OneSaber/Expert". Refuses anything the game does not have.
std::string mapKey(const Value& mode, const Value& difficulty);

inline constexpr const char* COLORS[] = {"saberAColor", "saberBColor", "environmentColor0", "environmentColor1", "environmentColorW",
                                         "environmentColor0Boost", "environmentColor1Boost", "environmentColorWBoost", "obstaclesColor"};
inline constexpr const char* LEGACY_COLORS[] = {"_colorLeft", "_colorRight", "_envColorLeft", "_envColorRight", "_envColorWhite",
                                                "_envColorLeftBoost", "_envColorRightBoost", "_envColorWhiteBoost", "_obstacleColor"};

struct Palette {
    std::array<std::optional<std::array<double, 4>>, 9> colors;
    bool empty() const;
    bool operator==(const Palette& other) const { return colors == other.colors; }
};
struct Presentation {
    double lufs = -14, offset = 0;
    std::array<Palette, 5> palettes;
};
std::optional<Presentation> presentationOf(const Value& info);  // Empty when everything is standard.
Value schemeColor(const Value& color);                          // InfoV4 colour text or object -> checked object.
Value difficultyCustomV4(const Value& custom);

enum class Place { Info, DifficultyV2, DifficultyV4 };
void checkMetadata(const Value& custom, Place place);  // Refuses mods and anything unknown.
Value withoutInertIndices(Value chart);
bool playable(const Value& chart);

bool isStage(const Value& name);  // One of the 42 stages in the PS4 game.
bool isLightType(const Value& type);

struct Range {
    const char* key;
    double low, high;
    bool whole;
};
using Ranges = std::initializer_list<Range>;
std::string rangeText(double low, double high);
double finite(const Value& value, const std::string& name, double low, double high);
const Value& checkNumber(const Value& value, const std::string& name, double low = 0, double high = 1000000, bool whole = false);
void onlyFields(const Value& value, std::initializer_list<const char*> fields, const std::string& name);
const Array& boundedRows(const Value& value, const std::string& name, size_t limit = 200000);
void checkRecord(const Value& value, const std::vector<Range>& fields, const std::string& name);

}  // namespace orb
