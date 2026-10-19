#include <cambc.h>
#include "draft.h"
#include <algorithm>
#include <array>

// Fixed draft order, matching the lineups that kept beating us on the ladder:
// Cassi & Issac (two bodies for one pick), Varg (top gem banker), Stellar
// (top killer), Tavi, Ryth. v3/v4 dropped Cassi & Issac because v2 fed them
// as double kills, but played aggressively and together they won 24 of 34
// local games against v4.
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
