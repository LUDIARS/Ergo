// ergo_situation - per-layer selection: priority and id order, enter / exit waits, no flapping,
// the page unit, pins (T-1).

#include "gtest/gtest.h"

#include "ergo/situation/runtime.h"
#include "harbor_fixture.h"

#include <memory>
#include <string>
#include <vector>

using namespace ergo::situation;

namespace {

std::string active(const Runtime& runtime, const std::string& layer) {
    for (const LayerSnapshot& item : runtime.snapshot().layers) {
        if (item.layer == layer) return item.active;
    }
    return "?";
}

std::string definition(const std::string& id, const std::string& layer, int priority, const std::string& when) {
    return "{\"schema\":\"ergo-situation-v1\",\"id\":\"" + id + "\",\"layer\":\"" + layer +
           "\",\"priority\":" + std::to_string(priority) + (when.empty() ? "" : ",\"when\":" + when) + "}";
}

LoadResult load_with(const std::vector<std::pair<std::string, std::string>>& extra,
                     const std::string& set_json = std::string()) {
    std::vector<MemoryFile> files = harbor::files();
    if (!set_json.empty()) harbor::put(files, "set.json", set_json);
    for (const auto& [id, text] : extra) harbor::put(files, "situations/" + id + ".situation.json", text);
    return load_set_from_memory(files);
}

std::string events_text(Runtime& runtime) {
    std::string out;
    for (const Event& e : runtime.drain_events()) {
        out += std::string(to_string(e.kind)) + ":" + e.layer + ":" + e.id + "@" + std::to_string(e.tick) + " ";
    }
    return out;
}

} // namespace

TEST(SituationSelection, FixtureIsUsable) {
    const LoadResult loaded = harbor::load();
    EXPECT_FALSE(has_errors(loaded.findings));
    ASSERT_TRUE(loaded.ok());
    EXPECT_EQ(loaded.set->definitions.size(), 5u);
}

TEST(SituationSelection, FactSequenceGivesTheExpectedSituations) {
    const LoadResult loaded = harbor::load();
    ASSERT_TRUE(loaded.ok());
    Runtime runtime(loaded.set, loaded.lock);

    Facts facts = harbor::facts_at(12);
    runtime.tick(facts, 16);
    EXPECT_EQ(active(runtime, "place"), "harbor-day");
    EXPECT_EQ(active(runtime, "weather"), "");
    EXPECT_EQ(events_text(runtime), "enter:place:harbor-day@0 ");

    // Evening: night replaces day in the same tick (enter hold 0), no empty tick in between.
    facts.set("clock.hour", Value::number(20));
    facts.set("weather.kind", Value::text("rain"));
    runtime.tick(facts, 16);
    EXPECT_EQ(active(runtime, "place"), "harbor-night");
    EXPECT_EQ(active(runtime, "weather"), "rain");
    EXPECT_EQ(events_text(runtime), "exit:place:harbor-day@1 enter:place:harbor-night@1 enter:weather:rain@1 ");

    // The needs of the active definitions are resolved through the lock.
    ASSERT_EQ(runtime.directive().needs.size(), 1u);
    EXPECT_EQ(runtime.directive().needs[0].situation, "harbor-night");
    EXPECT_EQ(runtime.directive().needs[0].need_id, "amb");
    EXPECT_EQ(runtime.directive().needs[0].file, "audio/harbor_night_loop.bin");
    EXPECT_TRUE(runtime.directive().needs[0].state == LockState::Resolved);

    // Leaving the harbor: the place layer waits one tick (exit hold 1), then empties.
    facts.set("area.name", Value::text("market"));
    runtime.tick(facts, 16);
    EXPECT_EQ(active(runtime, "place"), "harbor-night");
    runtime.tick(facts, 16);
    EXPECT_EQ(active(runtime, "place"), "");
    EXPECT_EQ(events_text(runtime), "exit:place:harbor-night@3 ");
    EXPECT_TRUE(runtime.directive().needs.empty());
    EXPECT_EQ(runtime.tick_count(), 4u);
}

TEST(SituationSelection, HigherPriorityThenSmallerIdWins) {
    const std::string at_harbor = R"({"fact":"area.name","op":"eq","value":"harbor"})";
    const LoadResult  loaded    = load_with({{"aaa-harbor", definition("aaa-harbor", "place", 10, at_harbor)}});
    ASSERT_TRUE(loaded.ok());
    // Same layer and priority is allowed, with a warning.
    EXPECT_TRUE(harbor::has_code(loaded.findings, "SIT-C05"));
    Runtime runtime(loaded.set);
    runtime.tick(harbor::facts_at(12), 16);
    EXPECT_EQ(active(runtime, "place"), "aaa-harbor");   // "aaa-harbor" < "harbor-day"

    const LoadResult top = load_with({{"aaa-harbor", definition("aaa-harbor", "place", 10, at_harbor)},
                                      {"zzz-top", definition("zzz-top", "place", 20, at_harbor)}});
    ASSERT_TRUE(top.ok());
    Runtime second(top.set);
    second.tick(harbor::facts_at(12), 16);
    EXPECT_EQ(active(second, "place"), "zzz-top");
}

TEST(SituationSelection, UnknownIsNotTreatedAsTrue) {
    const LoadResult loaded = harbor::load();
    ASSERT_TRUE(loaded.ok());
    Runtime runtime(loaded.set);
    Facts   facts;
    facts.set("area.name", Value::text("harbor"));   // clock.hour is missing
    for (int i = 0; i < 5; ++i) runtime.tick(facts, 16);
    EXPECT_EQ(active(runtime, "place"), "");
    EXPECT_TRUE(runtime.drain_events().empty());

    const Snapshot snapshot = runtime.snapshot(&facts);
    for (const DefinitionSnapshot& def : snapshot.definitions) {
        if (def.id != "harbor-night") continue;
        EXPECT_TRUE(def.when == Tri::Unknown);
        ASSERT_EQ(def.missing.size(), 1u);
        EXPECT_EQ(def.missing[0], "clock.hour");
    }
}

TEST(SituationSelection, EnterHoldNeedsConsecutiveTicks) {
    const LoadResult loaded = harbor::load();
    ASSERT_TRUE(loaded.ok());
    Runtime runtime(loaded.set);
    Facts   facts = harbor::facts_at(12);
    facts.set("event.ferry", Value::boolean(true));

    runtime.tick(facts, 16);   // first seen: wait 0 of 2
    EXPECT_EQ(active(runtime, "event"), "");
    runtime.tick(facts, 16);   // 1 of 2
    EXPECT_EQ(active(runtime, "event"), "");
    facts.set("event.ferry", Value::boolean(false));
    runtime.tick(facts, 16);   // interrupted: the wait starts over
    facts.set("event.ferry", Value::boolean(true));
    runtime.tick(facts, 16);   // 0 of 2
    runtime.tick(facts, 16);   // 1 of 2
    EXPECT_EQ(active(runtime, "event"), "");
    runtime.tick(facts, 16);   // 2 of 2
    EXPECT_EQ(active(runtime, "event"), "ferry-arrival");
}

TEST(SituationSelection, ExitHoldRestartsWhenTheConditionReturns) {
    const std::string set_json = R"JSON({"schema":"ergo-situation-set-v1","layers":[{"id":"place"},{"id":"weather"},
        {"id":"event"}],"enter_hold":0,"exit_hold":3})JSON";
    const LoadResult loaded = load_with({}, set_json);
    ASSERT_TRUE(loaded.ok());
    Runtime runtime(loaded.set);
    Facts   facts = harbor::facts_at(12);
    facts.set("weather.kind", Value::text("rain"));
    runtime.tick(facts, 16);
    ASSERT_EQ(active(runtime, "weather"), "rain");   // rain uses the set's exit hold of 3

    facts.set("weather.kind", Value::text("clear"));
    runtime.tick(facts, 16);   // 0 of 3
    runtime.tick(facts, 16);   // 1 of 3
    facts.set("weather.kind", Value::text("rain"));
    runtime.tick(facts, 16);   // back to true: the wait is dropped
    facts.set("weather.kind", Value::text("clear"));
    runtime.tick(facts, 16);   // 0 of 3
    runtime.tick(facts, 16);   // 1
    runtime.tick(facts, 16);   // 2
    EXPECT_EQ(active(runtime, "weather"), "rain");
    runtime.tick(facts, 16);   // 3 of 3
    EXPECT_EQ(active(runtime, "weather"), "");
}

TEST(SituationSelection, AnEqualPriorityCandidateDoesNotReplaceAHoldingOne) {
    const LoadResult loaded = load_with({
        {"aaa-late", definition("aaa-late", "place", 10, R"({"fact":"clock.hour","op":"ge","value":10})")},
        {"top", definition("top", "place", 20, R"({"fact":"clock.hour","op":"ge","value":15})")},
    });
    ASSERT_TRUE(loaded.ok());
    Runtime runtime(loaded.set);
    Facts   facts = harbor::facts_at(8);
    runtime.tick(facts, 16);
    ASSERT_EQ(active(runtime, "place"), "harbor-day");

    // "aaa-late" now also holds and sorts first, but its priority is not higher: no flapping.
    facts.set("clock.hour", Value::number(12));
    for (int i = 0; i < 4; ++i) runtime.tick(facts, 16);
    EXPECT_EQ(active(runtime, "place"), "harbor-day");

    // A strictly higher priority takes over.
    facts.set("clock.hour", Value::number(16));
    runtime.tick(facts, 16);
    EXPECT_EQ(active(runtime, "place"), "top");

    // When "top" stops holding, the best remaining candidate enters at once.
    facts.set("clock.hour", Value::number(12));
    runtime.tick(facts, 16);
    EXPECT_EQ(active(runtime, "place"), "aaa-late");
}

TEST(SituationSelection, PageUnitCountsOnlyAdvancedPages) {
    const std::string set_json = R"JSON({"schema":"ergo-situation-set-v1","unit":"page","layers":[{"id":"place"},
        {"id":"weather"},{"id":"event"}],"enter_hold":0,"exit_hold":1})JSON";
    const LoadResult loaded = load_with({}, set_json);
    ASSERT_TRUE(loaded.ok());
    EXPECT_TRUE(loaded.set->unit == Unit::Page);
    Runtime runtime(loaded.set);
    Facts   facts = harbor::facts_at(12);
    facts.set("event.ferry", Value::boolean(true));

    for (int i = 0; i < 10; ++i) runtime.tick(facts, 16);   // no page advanced: the wait does not move
    EXPECT_EQ(active(runtime, "event"), "");
    runtime.advance_unit();
    runtime.tick(facts, 16);                                // 1 of 2
    EXPECT_EQ(active(runtime, "event"), "");
    runtime.advance_unit();
    runtime.tick(facts, 16);                                // 2 of 2
    EXPECT_EQ(active(runtime, "event"), "ferry-arrival");

    // The exit wait (1 page) does not run on ticks either.
    facts.set("event.ferry", Value::boolean(false));
    for (int i = 0; i < 10; ++i) runtime.tick(facts, 16);
    EXPECT_EQ(active(runtime, "event"), "ferry-arrival");
    runtime.advance_unit();
    runtime.tick(facts, 16);
    EXPECT_EQ(active(runtime, "event"), "");
}

TEST(SituationSelection, DefinitionWithoutWhenIsNeverSelectedByFacts) {
    const LoadResult loaded = load_with({{"manual", definition("manual", "event", 99, "")}});
    ASSERT_TRUE(loaded.ok());
    EXPECT_TRUE(harbor::has_code(loaded.findings, "SIT-C07", "manual"));
    Runtime runtime(loaded.set);
    for (int i = 0; i < 3; ++i) runtime.tick(harbor::facts_at(12), 16);
    EXPECT_EQ(active(runtime, "event"), "");
}

TEST(SituationSelection, PinHoldsALayerAgainstTheFacts) {
    const LoadResult loaded = load_with({{"manual", definition("manual", "event", 99, "")}});
    ASSERT_TRUE(loaded.ok());
    Runtime runtime(loaded.set);
    Facts   facts = harbor::facts_at(23);
    runtime.tick(facts, 16);
    ASSERT_EQ(active(runtime, "place"), "harbor-night");

    if (!dev_build()) {
        // T-7: a shipping build ignores pins.
        EXPECT_FALSE(runtime.pin("place", "harbor-day"));
        runtime.tick(facts, 16);
        EXPECT_EQ(active(runtime, "place"), "harbor-night");
        return;
    }
    EXPECT_FALSE(runtime.pin("place", "rain"));          // rain lives on another layer
    EXPECT_FALSE(runtime.pin("nowhere", "harbor-day"));
    EXPECT_FALSE(runtime.pin("place", "unknown"));
    ASSERT_TRUE(runtime.pin("place", "harbor-day"));
    ASSERT_TRUE(runtime.pin("event", "manual"));         // a definition without `when` can be pinned
    runtime.drain_events();
    runtime.tick(facts, 16);
    EXPECT_EQ(active(runtime, "place"), "harbor-day");
    EXPECT_EQ(active(runtime, "event"), "manual");
    EXPECT_EQ(events_text(runtime), "exit:place:harbor-night@1 enter:place:harbor-day@1 enter:event:manual@1 ");
    for (int i = 0; i < 5; ++i) runtime.tick(facts, 16);
    EXPECT_EQ(active(runtime, "place"), "harbor-day");   // still pinned although its condition is false

    // Unpinned: the facts decide again (night is true and enters at once).
    runtime.unpin("place");
    runtime.tick(facts, 16);
    EXPECT_EQ(active(runtime, "place"), "harbor-night");
    runtime.unpin_all();
    runtime.tick(facts, 16);   // exit wait 0 of 1
    runtime.tick(facts, 16);   // 1 of 1
    EXPECT_EQ(active(runtime, "event"), "");
}

TEST(SituationSelection, SwapSetKeepsActiveIdsThatStillExist) {
    const LoadResult loaded = harbor::load();
    ASSERT_TRUE(loaded.ok());
    Runtime runtime(loaded.set, loaded.lock);
    Facts   facts = harbor::facts_at(23);
    facts.set("weather.kind", Value::text("fog"));
    runtime.tick(facts, 16);
    ASSERT_EQ(active(runtime, "place"), "harbor-night");
    ASSERT_EQ(active(runtime, "weather"), "fog");

    // The new set has no "fog".
    std::vector<MemoryFile> files = harbor::files();
    for (auto it = files.begin(); it != files.end(); ++it) {
        if (it->path == "situations/fog.situation.json") {
            files.erase(it);
            break;
        }
    }
    const LoadResult next = load_set_from_memory(files);
    ASSERT_TRUE(next.ok());
    ASSERT_TRUE(runtime.swap_set(next.set, next.lock));
    EXPECT_EQ(active(runtime, "place"), "harbor-night");
    EXPECT_EQ(active(runtime, "weather"), "");
    // Events raised before the swap are still delivered.
    EXPECT_EQ(events_text(runtime), "enter:place:harbor-night@0 enter:weather:fog@0 ");

    // An unusable set is refused and nothing changes.
    auto broken = std::make_shared<Set>();
    EXPECT_FALSE(runtime.swap_set(broken, nullptr));
    EXPECT_EQ(active(runtime, "place"), "harbor-night");
}

TEST(SituationSelection, AnUnusableSetGivesAnInertRuntime) {
    auto    empty = std::make_shared<Set>();   // never sealed
    Runtime runtime(empty);
    runtime.tick(harbor::facts_at(12), 16);
    EXPECT_TRUE(runtime.set() == nullptr);
    EXPECT_TRUE(runtime.directive().values.empty());
    EXPECT_TRUE(runtime.snapshot().layers.empty());
}
