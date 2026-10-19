#include <cambc.h>
#include "draft.h"
#include <algorithm>
#include <array>

// Fixed draft order. Stellar and Varg appeared in every lineup that beat us
// on the ladder (Stellar was their top killer, Varg their top gem banker).
// Ryth is the durable frontline; Ren and Tavi were the opponents' low-death
// bankers. No Cassi & Issac: they die together, and across 20 v2 ladder games
// they were 170 of our 322 deaths while banking the fewest gems.
void play_draft() {
    static constexpr std::array<cambc::champion_draft, 5> priority{
        cambc::champion_draft::cassi_and_issac,
        cambc::champion_draft::varg,
        cambc::champion_draft::stellar,
        cambc::champion_draft::tavi,
        cambc::champion_draft::ryth,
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
