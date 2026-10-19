#pragma once

// Role (stat priority, scheduling priority) is derived from champion_name(),
// so the only per-champion state we keep is whether we've set priority yet.
class Bot {
    bool initialized = false;

public:
    // Init once, shop, retreat, heal, fight (ability combo + focus fire), bank gems, farm.
    void play_turn();
};
