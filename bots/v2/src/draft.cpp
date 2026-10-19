#include <cambc.h>
#include "draft.h"
#include <algorithm>
#include <array>

// Fixed draft order. Cassi & Issac is two farming bodies for one pick, Varg's
// splash clears camp groups fastest, Ryth is the durable frontline, Stellar
// is ranged burst, Vendetta snowballs on kills. A 3-pick map still yields
// four bodies (Cassi, Issac, Varg, Ryth).
void play_draft() {
    static constexpr std::array<cambc::champion_draft, 5> priority{
        cambc::champion_draft::cassi_and_issac,
        cambc::champion_draft::varg,
        cambc::champion_draft::ryth,
        cambc::champion_draft::stellar,
        cambc::champion_draft::vendetta,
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
