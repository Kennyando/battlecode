// Temporary benchmark opponent: drafts, then does nothing.
#include <cambc.h>
#include <algorithm>

int main() {
    while (true) {
        if (cambc::is_draft()) {
            const auto chosen = cambc::draft::current_draft(cambc::team::ally);
            for (int i = 0; i < 11; ++i) {
                auto c = static_cast<cambc::champion_draft>(i);
                if (std::find(chosen.begin(), chosen.end(), c) == chosen.end()) { cambc::draft::pick(c); break; }
            }
        }
        cambc::end_turn();
    }
}
