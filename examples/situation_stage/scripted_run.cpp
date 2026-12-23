#include "scripted_run.h"

#include <cstddef>
#include <cstdio>
#include <string>
#include <vector>

namespace harbor_example {

namespace {

namespace sit = ergo::situation;

/// One step of the fixed story, and the situations it is meant to give (place / weather / event).
struct Beat {
    double      hour;
    const char* weather;
    bool        ferry;
    const char* place;
    const char* sky;
    const char* event;
};

// 200 ms per tick. The set's exit wait is 1 tick, the ferry's enter wait 2 ticks.
const Beat kStory[] = {
    {9, "clear", false, "harbor-day", "", ""},
    {12, "clear", false, "harbor-day", "", ""},
    {12, "rain", false, "harbor-day", "rain", ""},
    {18, "rain", false, "harbor-day", "rain", ""},
    {20, "rain", false, "harbor-night", "rain", ""},
    {20, "fog", false, "harbor-night", "fog", ""},
    {21, "fog", true, "harbor-night", "fog", ""},
    {21, "fog", true, "harbor-night", "fog", ""},
    {21, "fog", true, "harbor-night", "fog", "ferry-arrival"},
    {23, "clear", false, "harbor-night", "fog", "ferry-arrival"},
    {23, "clear", false, "harbor-night", "", ""},
    {3, "clear", false, "harbor-night", "", ""},
    {6, "clear", false, "harbor-day", "", ""},
};

const char* kRecipes[] = {"harbor-day/market", "harbor-night/pier", "ferry-arrival/quay"};

std::string text_of(const sit::Value& value) {
    if (value.is_bool()) return value.b ? "true" : "false";
    if (value.is_string()) return "\"" + value.s + "\"";
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%.3g", value.n);
    return buffer;
}

std::string active_of(const sit::Snapshot& snapshot, const char* layer) {
    for (const sit::LayerSnapshot& item : snapshot.layers) {
        if (item.layer == layer) return item.active;
    }
    return "?";
}

/// Counts differences between what happened and what the example is meant to show.
struct Checker {
    bool enabled  = false;
    int  failures = 0;

    void expect(bool ok, const std::string& what) {
        if (!enabled || ok) return;
        ++failures;
        std::printf("  CHECK FAILED: %s\n", what.c_str());
    }
};

void run_story(Session& session, Checker& checker) {
    std::printf("== facts -> situations (200 ms per tick) ==\n");
    std::size_t tick = 0;
    for (const Beat& beat : kStory) {
        session.world.set_hour(beat.hour);
        session.world.set_weather(beat.weather);
        session.world.set_ferry(beat.ferry);
        session.tick(200.0);

        const sit::Snapshot snapshot = session.runtime->snapshot();
        const std::string   place    = active_of(snapshot, "place");
        const std::string   sky      = active_of(snapshot, "weather");
        const std::string   event    = active_of(snapshot, "event");
        std::string changed;
        for (const sit::DirectiveValue& value : session.runtime->directive().values) {
            if (value.changed) changed += " " + value.key + "=" + text_of(value.value);
        }
        std::printf("tick %2zu  hour=%-2g weather=%-5s ferry=%d | place=%-12s weather=%-4s event=%-13s |%s\n", tick,
                    beat.hour, beat.weather, beat.ferry ? 1 : 0, place.empty() ? "-" : place.c_str(),
                    sky.empty() ? "-" : sky.c_str(), event.empty() ? "-" : event.c_str(),
                    changed.empty() ? " (no key changed)" : changed.c_str());
        for (const sit::Event& e : session.runtime->drain_events()) {
            std::printf("         %s %s/%s\n", sit::to_string(e.kind), e.layer.c_str(), e.id.c_str());
        }
        const std::string at = "tick " + std::to_string(tick);
        checker.expect(place == beat.place, at + ": place is '" + place + "', expected '" + beat.place + "'");
        checker.expect(sky == beat.sky, at + ": weather is '" + sky + "', expected '" + beat.sky + "'");
        checker.expect(event == beat.event, at + ": event is '" + event + "', expected '" + beat.event + "'");
        ++tick;
    }
    std::printf("needs of the active situations:");
    for (const sit::DirectiveNeed& need : session.runtime->directive().needs) {
        std::printf(" %s->%s", need.asset.c_str(), need.file.empty() ? need.name.c_str() : need.file.c_str());
    }
    std::printf("\n\n");
}

/// Stage one recipe to the end and return its report. False when it could not be requested.
bool stage(Session& session, const std::string& id, sit::StageReport& report) {
    const sit::StageRecipe* recipe = session.loaded.set->find_stage(id);
    std::string             err;
    if (!recipe || !session.director->request(*recipe, err)) {
        std::printf("  %-20s could not be staged: %s\n", id.c_str(), recipe ? err.c_str() : "no such recipe");
        return false;
    }
    // One boundary is enough here (no prepare budget); the loop is how a host with one would wait.
    for (int i = 0; i < 64 && session.director->phase() == sit::StagePhase::Preparing; ++i) session.tick(16.0);
    report = session.director->last_report();
    return true;
}

void print_report(const char* pass, const sit::StageReport& report, sit::StagePhase phase) {
    std::printf("  %-6s %-20s %-8s steps=%-2zu skipped=%-2zu scenes(mounted=%zu reused=%zu) "
                "assets(loaded=%zu reused=%zu) files=%zu bytes=%-4zu prepare=%.3fms apply=%.3fms\n",
                pass, report.recipe_id.c_str(), sit::to_string(phase), report.steps, report.skipped,
                report.scenes_mounted, report.scenes_reused, report.assets_loaded, report.assets_reused,
                report.files_read, report.bytes_read, report.prepare_ms, report.apply_ms);
    for (const sit::StageFailure& failure : report.failures) {
        std::printf("         %s %s %s: %s\n", failure.fatal ? "stopped at" : "skipped", failure.step.c_str(),
                    failure.target.c_str(), failure.reason.c_str());
    }
}

void run_stages(Session& session, Checker& checker) {
    std::printf("== staging the three recipes, twice ==\n");
    if (!sit::dev_build()) {
        std::printf("  staging is not available in this build (ERGO_BUILD_SITUATION_LINK=OFF)\n");
        std::string             err;
        const sit::StageRecipe* recipe = session.loaded.set->find_stage(kRecipes[0]);
        checker.expect(recipe != nullptr && !session.director->request(*recipe, err),
                       "a shipping build accepted a stage request");
        return;
    }
    const std::string before = session.world.describe();
    std::printf("  before: %s\n", before.c_str());

    for (int pass = 1; pass <= 2; ++pass) {
        for (const char* id : kRecipes) {
            sit::StageReport report;
            if (!stage(session, id, report)) {
                checker.expect(false, std::string("recipe '") + id + "' was refused");
                continue;
            }
            print_report(pass == 1 ? "first" : "second", report, session.director->phase());
            std::printf("         %s | place=%s\n", session.world.describe().c_str(),
                        active_of(session.runtime->snapshot(), "place").c_str());
            const std::string at = std::string(id) + (pass == 1 ? " (first)" : " (second)");
            checker.expect(session.director->phase() == sit::StagePhase::Applied, at + ": not applied");
            checker.expect(report.failures.empty(), at + ": the report lists failures");
            // The scene every recipe shares is mounted once and never taken down in between.
            checker.expect(session.world.graph().is_mounted("harbor"), at + ": the common scene is gone");
            checker.expect(session.world.graph().scene_count() == 2, at + ": not exactly two scenes mounted");
            if (pass == 1) checker.expect(report.files_read > 0, at + ": nothing was read on the first pass");
            // Everything was parsed and loaded on the first pass.
            if (pass == 2) checker.expect(report.files_read == 0, at + ": a file was read on the second pass");
        }
    }

    // The same recipe right after itself: nothing to do at all.
    sit::StageReport again;
    if (stage(session, kRecipes[2], again)) {
        print_report("again", again, session.director->phase());
        checker.expect(again.steps == 0 && again.files_read == 0 && again.skipped > 0,
                       "the same recipe twice in a row still did something");
    }

    session.director->request_clear();
    session.tick(16.0);
    session.tick(16.0);
    const std::string after = session.world.describe();
    std::printf("  clear:  %s\n", after.c_str());
    checker.expect(after == before, "the world after the clear differs from the world before the first stage");
    checker.expect(session.facts.overrides().empty(), "fact overrides are left after the clear");
    checker.expect(session.world.assets().held().empty(), "assets are still held after the clear");
}

} // namespace

int run_scripted(Session& session, bool check) {
    Checker checker;
    checker.enabled = check;
    std::printf("situation set: %zu layers, %zu keys, %zu definitions, %zu stage recipes, hash %s\n\n",
                session.loaded.set->layers.size(), session.loaded.set->keys.size(),
                session.loaded.set->definitions.size(), session.loaded.set->stages.size(),
                sit::set_hash(*session.loaded.set, session.loaded.lock.get()).c_str());
    run_story(session, checker);
    run_stages(session, checker);
    if (check) std::printf("\ncheck: %s (%d difference(s))\n", checker.failures == 0 ? "ok" : "FAILED", checker.failures);
    return checker.failures == 0 ? 0 : 1;
}

} // namespace harbor_example
