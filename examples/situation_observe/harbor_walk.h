#pragma once

// A scripted walk through a fictional harbor: what the game knows at every tick, and the picture on
// the screen. The rain and the tense moment are on the picture only: the game does not publish them.

#include "ergo/situation/facts.h"
#include "ergo/situation/trace.h"

#include <cstdint>
#include <string>

namespace harbor_walk {

constexpr std::uint64_t kWalkTicks = 3360;   // 56 s at 60 Hz

struct Moment {
    ergo::situation::Facts      facts;    // area.name, clock.hour
    ergo::situation::SoundState sound;
    double                      route_step = 0;
    bool                        raining    = false;
    bool                        tense      = false;   // something large moves in the water
    bool                        menu_open  = false;
};

Moment moment_at(std::uint64_t tick);

/// The screen of a moment as a PNG.
std::string draw(const Moment& moment);

/// Play the whole walk into `<root>/<name>`.
bool record_walk(const std::string& root, const std::string& name, std::string& err);

} // namespace harbor_walk
