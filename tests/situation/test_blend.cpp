// ergo_situation - layering and transitions of key values: the upper layer wins, defaults come
// back, linear and step blending, retargeting mid-transition, previews (T-1).

#include "gtest/gtest.h"

#include "ergo/situation/runtime.h"
#include "harbor_fixture.h"

#include <string>

using namespace ergo::situation;

namespace {

const DirectiveValue& value_of(const Runtime& runtime, const std::string& key) {
    static const DirectiveValue kNone;
    for (const DirectiveValue& value : runtime.directive().values) {
        if (value.key == key) return value;
    }
    return kNone;
}

double num(const Runtime& runtime, const std::string& key) { return value_of(runtime, key).value.n; }

const char* kExposure = "look.exposure";
const char* kLut      = "look.lut";
const char* kGain     = "sound.bus.ambience.gain_db";
const char* kRain     = "fx.rain";

} // namespace

TEST(SituationBlend, DirectiveListsEveryKeyWithItsDefault) {
    const LoadResult loaded = harbor::load();
    ASSERT_TRUE(loaded.ok());
    Runtime runtime(loaded.set);
    // Before the first tick the directive already holds the defaults.
    ASSERT_EQ(runtime.directive().values.size(), 4u);
    EXPECT_EQ(runtime.directive().values[0].key, kExposure);
    EXPECT_EQ(runtime.directive().values[1].key, kLut);
    EXPECT_TRUE(value_of(runtime, kLut).apply == Apply::Swap);

    Facts nowhere;
    runtime.tick(nowhere, 16);
    // The first tick marks everything changed so a host applies the initial state.
    for (const DirectiveValue& value : runtime.directive().values) EXPECT_TRUE(value.changed);
    EXPECT_DOUBLE_EQ(num(runtime, kExposure), 0.0);
    EXPECT_EQ(value_of(runtime, kLut).value.s, "");
    EXPECT_FALSE(value_of(runtime, kRain).value.b);

    runtime.tick(nowhere, 16);
    for (const DirectiveValue& value : runtime.directive().values) EXPECT_FALSE(value.changed);
}

TEST(SituationBlend, UpperLayerWinsPerKey) {
    const LoadResult loaded = harbor::load();
    ASSERT_TRUE(loaded.ok());
    Runtime runtime(loaded.set);
    Facts   facts = harbor::facts_at(12);
    facts.set("weather.kind", Value::text("rain"));
    runtime.tick(facts, 16);   // the first tick lands on the targets directly
    // rain (weather) writes the exposure over harbor-day (place); the LUT only harbor-day writes.
    EXPECT_DOUBLE_EQ(num(runtime, kExposure), -0.2);
    EXPECT_EQ(value_of(runtime, kLut).value.s, "day_warm");
    EXPECT_TRUE(value_of(runtime, kRain).value.b);
    EXPECT_DOUBLE_EQ(num(runtime, kGain), 0.0);
}

TEST(SituationBlend, LinearKeysMoveOverTheEnteringTransitionAndStepKeysJump) {
    const LoadResult loaded = harbor::load();
    ASSERT_TRUE(loaded.ok());
    Runtime runtime(loaded.set);
    Facts   facts = harbor::facts_at(23);
    runtime.tick(facts, 100);
    EXPECT_DOUBLE_EQ(num(runtime, kExposure), -0.6);
    EXPECT_DOUBLE_EQ(num(runtime, kGain), -3.0);
    ASSERT_EQ(value_of(runtime, kLut).value.s, "night_teal");

    // Day enters with the set's 400 ms. The switch tick starts the move; the output is unchanged.
    facts.set("clock.hour", Value::number(12));
    runtime.tick(facts, 100);
    EXPECT_DOUBLE_EQ(num(runtime, kExposure), -0.6);
    EXPECT_FALSE(value_of(runtime, kExposure).changed);
    EXPECT_EQ(value_of(runtime, kLut).value.s, "day_warm");   // step: at the start of the transition
    EXPECT_TRUE(value_of(runtime, kLut).changed);

    runtime.tick(facts, 100);   // 100 / 400
    EXPECT_NEAR(num(runtime, kExposure), -0.4, 1e-9);
    EXPECT_TRUE(value_of(runtime, kExposure).changed);
    EXPECT_FALSE(value_of(runtime, kLut).changed);
    // A key only the leaving definition wrote goes back to its default over the same time.
    EXPECT_NEAR(num(runtime, kGain), -2.25, 1e-9);
    runtime.tick(facts, 100);   // 200 / 400
    EXPECT_NEAR(num(runtime, kExposure), -0.2, 1e-9);
    runtime.tick(facts, 100);   // 300 / 400
    runtime.tick(facts, 100);   // 400 / 400
    EXPECT_DOUBLE_EQ(num(runtime, kExposure), 0.2);
    EXPECT_DOUBLE_EQ(num(runtime, kGain), 0.0);
    runtime.tick(facts, 100);
    EXPECT_DOUBLE_EQ(num(runtime, kExposure), 0.2);
    EXPECT_FALSE(value_of(runtime, kExposure).changed);
}

TEST(SituationBlend, EmptyingALayerUsesTheLeavingDefinitionsOutTime) {
    const LoadResult loaded = harbor::load();
    ASSERT_TRUE(loaded.ok());
    Runtime runtime(loaded.set);
    Facts   facts = harbor::facts_at(23);
    runtime.tick(facts, 150);
    facts.set("area.name", Value::text("market"));
    runtime.tick(facts, 150);   // exit wait
    runtime.tick(facts, 150);   // the layer empties: harbor-night's out_ms (600) starts
    EXPECT_DOUBLE_EQ(num(runtime, kExposure), -0.6);
    EXPECT_EQ(value_of(runtime, kLut).value.s, "");
    runtime.tick(facts, 150);
    EXPECT_NEAR(num(runtime, kExposure), -0.45, 1e-9);
    runtime.tick(facts, 150);
    runtime.tick(facts, 150);
    EXPECT_NEAR(num(runtime, kExposure), -0.15, 1e-9);
    runtime.tick(facts, 150);
    EXPECT_DOUBLE_EQ(num(runtime, kExposure), 0.0);
}

TEST(SituationBlend, ANewTargetMidTransitionStartsFromTheCurrentOutput) {
    const LoadResult loaded = harbor::load();
    ASSERT_TRUE(loaded.ok());
    Runtime runtime(loaded.set);
    Facts   facts = harbor::facts_at(23);
    runtime.tick(facts, 100);
    facts.set("clock.hour", Value::number(12));
    runtime.tick(facts, 100);   // -0.6 -> 0.2 over 400 ms
    runtime.tick(facts, 100);   // -0.4
    runtime.tick(facts, 100);   // -0.2

    // Fog enters (weather, 400 ms) and writes -0.1: from the current output, with the new time.
    facts.set("weather.kind", Value::text("fog"));
    runtime.tick(facts, 100);   // advanced to 0.0 first, then retargeted from there
    EXPECT_NEAR(num(runtime, kExposure), 0.0, 1e-9);
    runtime.tick(facts, 100);
    EXPECT_NEAR(num(runtime, kExposure), -0.025, 1e-9);
    runtime.tick(facts, 300);
    EXPECT_DOUBLE_EQ(num(runtime, kExposure), -0.1);
}

TEST(SituationBlend, AZeroOrBrokenDeltaTimeDoesNotMoveATransition) {
    const LoadResult loaded = harbor::load();
    ASSERT_TRUE(loaded.ok());
    Runtime runtime(loaded.set);
    Facts   facts = harbor::facts_at(23);
    runtime.tick(facts, 100);
    facts.set("clock.hour", Value::number(12));
    runtime.tick(facts, 100);
    runtime.tick(facts, 0);
    runtime.tick(facts, -50);
    EXPECT_DOUBLE_EQ(num(runtime, kExposure), -0.6);
    runtime.tick(facts, 1000);   // far past the end: lands exactly on the target
    EXPECT_DOUBLE_EQ(num(runtime, kExposure), 0.2);
}

TEST(SituationBlend, PreviewWinsAndClearingRestoresWithoutATransition) {
    const LoadResult loaded = harbor::load();
    ASSERT_TRUE(loaded.ok());
    Runtime runtime(loaded.set);
    Facts   facts = harbor::facts_at(23);
    runtime.tick(facts, 100);
    EXPECT_DOUBLE_EQ(num(runtime, kExposure), -0.6);

    if (!dev_build()) {
        // T-7: a shipping build ignores previews.
        EXPECT_FALSE(runtime.preview(kExposure, Value::number(1.5)));
        runtime.tick(facts, 100);
        EXPECT_DOUBLE_EQ(num(runtime, kExposure), -0.6);
        return;
    }
    EXPECT_FALSE(runtime.preview("look.unknown", Value::number(1)));
    EXPECT_FALSE(runtime.preview(kExposure, Value::text("bright")));   // wrong type
    ASSERT_TRUE(runtime.preview(kExposure, Value::number(1.5)));
    ASSERT_TRUE(runtime.preview(kLut, Value::text("trial")));
    runtime.tick(facts, 100);
    EXPECT_DOUBLE_EQ(num(runtime, kExposure), 1.5);
    EXPECT_TRUE(value_of(runtime, kExposure).changed);
    EXPECT_EQ(value_of(runtime, kLut).value.s, "trial");

    // A preview outside the key's range is clamped.
    ASSERT_TRUE(runtime.preview(kExposure, Value::number(99)));
    runtime.tick(facts, 100);
    EXPECT_DOUBLE_EQ(num(runtime, kExposure), 4.0);

    // The blend goes on underneath: a situation change does not show while previewing.
    facts.set("clock.hour", Value::number(12));
    runtime.tick(facts, 100);
    EXPECT_DOUBLE_EQ(num(runtime, kExposure), 4.0);

    runtime.preview_clear();
    runtime.tick(facts, 100);   // back on the blended value of this tick (100 / 400 of -0.6 -> 0.2)
    EXPECT_NEAR(num(runtime, kExposure), -0.4, 1e-9);
    EXPECT_EQ(value_of(runtime, kLut).value.s, "day_warm");
}

TEST(SituationBlend, SwapSetCarriesKeyOutputsByName) {
    const LoadResult loaded = harbor::load();
    ASSERT_TRUE(loaded.ok());
    Runtime runtime(loaded.set);
    Facts   facts = harbor::facts_at(23);
    runtime.tick(facts, 100);
    EXPECT_DOUBLE_EQ(num(runtime, kExposure), -0.6);

    const LoadResult again = harbor::load();
    ASSERT_TRUE(runtime.swap_set(again.set, again.lock));
    EXPECT_DOUBLE_EQ(num(runtime, kExposure), -0.6);   // no jump to the default
    runtime.tick(facts, 100);
    EXPECT_DOUBLE_EQ(num(runtime, kExposure), -0.6);
    EXPECT_FALSE(value_of(runtime, kExposure).changed);
}
