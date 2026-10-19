#include <cambc.h>
#include "draft.h"
#include <algorithm>
#include <array>

// Fixed draft order instead of a random pick. Composition: two frontline
// melee with crowd control (Ryth, Marcella), a ranged burst mage (Stellar),
// a snowbally executioner (Vendetta), and a healer for sustained camp fights
// (Willow). Works for team sizes 3-5: a 3-pick map gets the CC/burst/execute
// core, a 5-pick map adds the second frontliner and the healer.
void play_draft() {
    static constexpr std::array<cambc::champion_draft, 5> priority{
        cambc::champion_draft::ryth,
        cambc::champion_draft::stellar,
        cambc::champion_draft::vendetta,
        cambc::champion_draft::marcella,
        cambc::champion_draft::willow,
    };

    const auto chosen = cambc::draft::current_draft(cambc::team::ally);

    for (auto candidate : priority) {
        if (std::find(chosen.begin(), chosen.end(), candidate) == chosen.end()) {
            cambc::draft::pick(candidate);
            return;
        }
    }

    // Priority list exhausted (shouldn't happen for team sizes <= 5): take
    // whatever's left rather than yielding the pick to the random fallback.
    for (int i = 0; i < 11; ++i) {
        auto candidate = static_cast<cambc::champion_draft>(i);
        if (std::find(chosen.begin(), chosen.end(), candidate) == chosen.end()) {
            cambc::draft::pick(candidate);
            return;
        }
    }
}
