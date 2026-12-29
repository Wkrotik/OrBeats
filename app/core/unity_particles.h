// The particle systems of PC models, as the emitters that the mod Custom Models plays (its particles.h).
#pragma once
#include "model_parts.h"

namespace orb {

struct Particles {
    bsm_emitter e{};  // Without its node, hand and materials.
    bool quads = false, trails = false;  // What it draws.
};
// Nothing if it makes no particles. Throws Refuse for kinds that cannot be shown.
std::optional<Particles> readParticles(const Value& system, const Value& renderer);
void fitParticles(std::vector<bsm_emitter>& all, size_t limit);  // Fewer of them, until each hand has at most `limit` vertices.

}  // namespace orb
