#include "ergo/hot_reload/config_store.h"

#include "gtest/gtest.h"
#include "temp_dir.h"

using ergo::hot_reload::ConfigStore;
using ergo_hot_reload_test::TempDir;
using ergo_hot_reload_test::write_text;

TEST(HotConfigStore, ParsesNumbersAndBooleans) {
    ConfigStore::Values values;
    std::string error;
    ASSERT_TRUE(ConfigStore::parse(R"({"gravity": -30, "jump": 12.5, "god_mode": true, "name": "x", "list": [1]})",
                                   values, error));
    EXPECT_DOUBLE_EQ(values.at("gravity"), -30.0);
    EXPECT_DOUBLE_EQ(values.at("jump"), 12.5);
    EXPECT_DOUBLE_EQ(values.at("god_mode"), 1.0);
    EXPECT_EQ(values.count("name"), 0u);  // not a number: ignored
    EXPECT_EQ(values.count("list"), 0u);
}

TEST(HotConfigStore, RefusesTextThatIsNotAnObject) {
    ConfigStore::Values values;
    std::string error;
    EXPECT_FALSE(ConfigStore::parse("[1, 2]", values, error));
    EXPECT_FALSE(error.empty());
    error.clear();
    EXPECT_FALSE(ConfigStore::parse("{\"a\": ", values, error));
    EXPECT_FALSE(error.empty());
}

TEST(HotConfigStore, StagedValuesApplyOnlyAtTheBoundary) {
    ConfigStore store;
    std::string error;
    ASSERT_TRUE(store.stage_text(R"({"gain": 2})", error));
    EXPECT_TRUE(store.has_pending());
    EXPECT_DOUBLE_EQ(store.number("gain", 1.0), 1.0);  // not applied yet
    EXPECT_TRUE(store.apply_pending());
    EXPECT_FALSE(store.has_pending());
    EXPECT_DOUBLE_EQ(store.number("gain", 1.0), 2.0);
    EXPECT_FALSE(store.apply_pending());                // nothing left
    EXPECT_DOUBLE_EQ(store.number("missing", 7.0), 7.0);
}

TEST(HotConfigStore, ABrokenFileKeepsTheCurrentValues) {
    ConfigStore store;
    std::string error;
    ASSERT_TRUE(store.stage_text(R"({"gain": 2})", error));
    store.apply_pending();
    EXPECT_FALSE(store.stage_text("{oops", error));
    EXPECT_FALSE(store.has_pending());
    EXPECT_DOUBLE_EQ(store.number("gain", 1.0), 2.0);
}

TEST(HotConfigStore, ANewConfigurationReplacesTheOldOneWhole) {
    ConfigStore store;
    std::string error;
    ASSERT_TRUE(store.stage_text(R"({"a": 1, "b": 2})", error));
    store.apply_pending();
    ASSERT_TRUE(store.stage_text(R"({"b": 3})", error));
    store.apply_pending();
    EXPECT_DOUBLE_EQ(store.number("a", -1.0), -1.0);  // removed keys fall back
    EXPECT_DOUBLE_EQ(store.number("b", -1.0), 3.0);
}

TEST(HotConfigStore, StagesAFile) {
    const TempDir dir("config_file");
    const auto file = dir / "tuning.json";
    write_text(file, R"({"speed": 4.25})");
    ConfigStore store;
    std::string error;
    ASSERT_TRUE(store.stage_file(file, error));
    store.apply_pending();
    EXPECT_DOUBLE_EQ(store.number("speed", 0.0), 4.25);
}

TEST(HotConfigStore, AMissingFileIsAnError) {
    const TempDir dir("config_missing");
    ConfigStore store;
    std::string error;
    EXPECT_FALSE(store.stage_file(dir / "nope.json", error));
    EXPECT_FALSE(error.empty());
    EXPECT_FALSE(store.has_pending());
}
