#include "harbor_walk.h"

#include "tiny_png.h"

#include "ergo/situation/trace_writer.h"

namespace harbor_walk {

namespace {

using ergo::situation::Value;

struct Step {
    std::uint64_t from;
    const char*   area;
    double        hour;
    double        route_step;
};

constexpr Step kSteps[] = {
    {0, "market", 16, 0},     {600, "harbor", 18, 1},    {1100, "harbor", 22, 1}, {1320, "harbor", 22, 2},
    {1560, "harbor", 22, 3},  {1860, "boathouse", 22, 4}, {2340, "harbor", 23, 5},
};

const Step& step_at(std::uint64_t tick) {
    const Step* now = &kSteps[0];
    for (const Step& step : kSteps) {
        if (step.from <= tick) now = &step;
    }
    return *now;
}

bool within(std::uint64_t tick, std::uint64_t from, std::uint64_t to) { return tick >= from && tick < to; }

enum Color : std::uint8_t { Sky, Ground, Wall, Lamp, Rain, Shape, Panel };

} // namespace

Moment moment_at(std::uint64_t tick) {
    const Step& step = step_at(tick);
    Moment      out;
    out.facts.set("area.name", Value::text(step.area));
    out.facts.set("clock.hour", Value::number(step.hour));
    out.route_step = step.route_step;
    out.raining    = within(tick, 1560, 1860);
    out.tense      = within(tick, 2640, 2880);
    out.menu_open  = within(tick, 2460, 2520);
    const std::string area = step.area;
    out.sound.events       = {area == "market" ? "amb_market" : area == "harbor" ? "amb_harbor" : "amb_room"};
    if (area == "harbor") out.sound.events.push_back("ship_engine_far");
    out.sound.buses = {{"ambience", area == "boathouse" ? 0.2 : 0.4}, {"music", 0.0}};
    return out;
}

std::string draw(const Moment& moment) {
    const std::string area   = moment.facts.get("area.name")->s;
    const double      hour   = moment.facts.get("clock.hour")->n;
    const bool        night  = hour >= 21;
    const bool        dusk   = hour >= 18 && !night;
    const bool        indoor = area == "boathouse";
    TinyImage         image;
    image.palette = {night ? std::array<std::uint8_t, 3>{16, 22, 48}
                           : dusk ? std::array<std::uint8_t, 3>{196, 116, 84} : std::array<std::uint8_t, 3>{150, 196, 232},
                     area == "market" ? std::array<std::uint8_t, 3>{176, 148, 104} : std::array<std::uint8_t, 3>{28, 58, 84},
                     {92, 72, 56},
                     {250, 222, 140},
                     {128, 150, 176},
                     {8, 10, 16},
                     {236, 236, 228}};
    image.fill(0, 11, 32, 18, Ground);
    if (area == "market") {
        for (int x = 2; x < 30; x += 7) image.fill(x, 7, x + 5, 12, Wall);
    } else if (indoor) {
        image.fill(0, 0, 32, 18, Wall);
        image.fill(20, 4, 27, 9, Sky);
    } else {
        image.fill(24, 3, 26, 12, Wall);   // a crane
        image.fill(18, 3, 26, 4, Wall);
    }
    if (night) image.fill(6, 4, 8, 6, Lamp);
    if (moment.raining) {
        for (int x = 1; x < 32; x += 4) image.fill(x, (x * 5) % 9, x + 1, (x * 5) % 9 + 4, Rain);
    }
    if (moment.tense) image.fill(10, 12, 21, 16, Shape);
    if (moment.menu_open) image.fill(4, 2, 28, 16, Panel);
    return encode_png(image);
}

bool record_walk(const std::string& root, const std::string& name, std::string& err) {
    ergo::situation::TraceWriter writer;
    if (!writer.open(root, name, {}, err)) return false;
    for (std::uint64_t tick = 0; tick <= kWalkTicks; ++tick) {
        const Moment moment = moment_at(tick);
        if (!writer.due(tick, moment.facts)) continue;   // the screen is only captured when it is kept
        const std::string            png = draw(moment);
        ergo::situation::TraceMoment now;
        now.t     = tick;
        now.facts = &moment.facts;
        now.png   = png;
        now.sound = &moment.sound;
        now.marks = {{"route.step", Value::number(moment.route_step)}};
        if (!writer.record(now, err)) return false;
    }
    return true;
}

} // namespace harbor_walk
