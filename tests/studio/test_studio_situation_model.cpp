// What the situation tab works out from the plugin's answers (situation_view_model): the
// definition a form describes, tried values and the try itself, the line for a game on another
// version of the definitions, and the text of a condition and of a stage report.
#include "situation_test_support.h"
#include "../../tools/studio/views/situation_view_model.h"

#include <gtest/gtest.h>

#include <chrono>

using namespace ergo::studio;
using namespace situation_test;
namespace model = ergo::studio::views::situation_model;

// ---- what the tab works out --------------------------------------------------------------------

TEST(StudioSituationModel, FormFieldsMakeTheDefinitionAndKeepTheRest) {
    const JsonValue base = parse(kNight);
    const JsonValue keys = parse(R"([{"key": "look.exposure", "channel": "look", "type": "number"},
        {"key": "fx.rain", "channel": "look", "type": "bool"}, {"key": "sound.music.state", "channel": "sound", "type": "string"}])");

    model::DefinitionFields fields = model::fields_of(base);
    EXPECT_EQ(fields.title, "Harbor at night");
    EXPECT_EQ(fields.priority, "10");
    EXPECT_EQ(fields.tags, "harbor, night");
    EXPECT_EQ(fields.values["look.exposure"], "-0.6");

    fields.title                        = "Harbor after dark";
    fields.priority                     = "12";
    fields.tags                         = "harbor,  late ,";
    fields.values["look.exposure"]      = "";       // no longer written
    fields.values["fx.rain"]            = "true";
    fields.values["sound.music.state"]  = "calm";
    std::string err;
    const auto  edited = model::edited_definition(base, keys, fields, err);
    ASSERT_TRUE(edited.has_value());
    EXPECT_EQ(text_at(*edited, "title"), "Harbor after dark");
    EXPECT_EQ(number_at(*edited, "priority"), 12.0);
    EXPECT_EQ(size_at(*edited->find("describe"), "tags"), 2u);
    const JsonValue* look = edited->find("channels")->find("look")->find("values");
    EXPECT_TRUE(look->find("look.exposure") == nullptr);
    EXPECT_TRUE(look->find("fx.rain")->as_bool());
    EXPECT_EQ(text_at(*edited->find("channels")->find("sound")->find("values"), "sound.music.state"), "calm");
    EXPECT_EQ(text_at(*edited, "studio_note"), "kept as it is");   // members the form does not edit stay
    EXPECT_EQ(size_at(*edited, "needs"), 1u);
    EXPECT_TRUE(base.find("channels")->find("look")->find("values")->find("look.exposure") != nullptr);   // base untouched

    fields.values["fx.rain"] = "maybe";
    EXPECT_FALSE(model::edited_definition(base, keys, fields, err).has_value());
    EXPECT_NE(err.find("fx.rain"), std::string::npos);
    fields.values["fx.rain"] = "true";
    fields.priority = "high";
    EXPECT_FALSE(model::edited_definition(base, keys, fields, err).has_value());
    fields.priority = "1";
    fields.when = "{not json";
    EXPECT_FALSE(model::edited_definition(base, keys, fields, err).has_value());
    fields.when = "";
    const auto unconditional = model::edited_definition(base, keys, fields, err);
    ASSERT_TRUE(unconditional.has_value());
    EXPECT_TRUE(unconditional->find("when") == nullptr);
}

TEST(StudioSituationModel, OnlyChosenTriedValuesAreWritten) {
    const JsonValue base = parse(kNight);
    const JsonValue keys = parse(R"([{"key": "look.exposure", "channel": "look", "type": "number"},
        {"key": "fx.rain", "channel": "look", "type": "bool"}])");
    const std::map<std::string, std::string> tried{{"look.exposure", "-0.6"}, {"fx.rain", "true"}};

    const auto differences = model::tried_differences(base, tried);
    ASSERT_EQ(differences.size(), 1u);   // the exposure equals what is saved
    EXPECT_EQ(differences[0].key, "fx.rain");
    EXPECT_EQ(differences[0].saved, "");
    EXPECT_EQ(differences[0].tried, "true");

    std::string err;
    const auto  none = model::with_tried_values(base, keys, {{"look.exposure", "1.25"}, {"fx.rain", "true"}}, {}, err);
    ASSERT_TRUE(none.has_value());
    EXPECT_EQ(number_at(*none->find("channels")->find("look")->find("values"), "look.exposure"), -0.6);

    const auto one = model::with_tried_values(base, keys, {{"look.exposure", "1.25"}, {"fx.rain", "true"}}, {"look.exposure"}, err);
    ASSERT_TRUE(one.has_value());
    const JsonValue* values = one->find("channels")->find("look")->find("values");
    EXPECT_EQ(number_at(*values, "look.exposure"), 1.25);
    EXPECT_TRUE(values->find("fx.rain") == nullptr);   // tried but not chosen

    EXPECT_FALSE(model::with_tried_values(base, keys, {{"look.exposure", "bright"}}, {"look.exposure"}, err).has_value());
}

TEST(StudioSituationModel, ATryIsWhatTheGameTookAndEndsWithThatGame) {
    const JsonValue live = parse(R"({"games": [{"app": "harbor-demo", "conn": 7, "set_hash": "aa"}]})");
    const JsonValue gone = parse(R"({"games": []})");
    const JsonValue back = parse(R"({"games": [{"app": "harbor-demo", "conn": 9, "set_hash": "aa"}]})");
    EXPECT_EQ(model::connection_of(live, ""), 7u);
    EXPECT_EQ(model::connection_of(live, "harbor-demo"), 7u);
    EXPECT_EQ(model::connection_of(live, "another"), 0u);
    EXPECT_EQ(model::connection_of(gone, ""), 0u);
    EXPECT_EQ(model::connection_of(JsonValue(), ""), 0u);   // `live` not answered yet

    model::Try a_try;
    EXPECT_FALSE(a_try.end_unless(0));                       // nothing tried: nothing to end
    a_try.took(7, {{"look.exposure", "0.6"}});
    a_try.took(7, {{"sound.ambience.gain_db", "-9"}});      // a game keeps tried values key by key
    ASSERT_EQ(a_try.values.size(), 2u);
    EXPECT_EQ(a_try.values.at("look.exposure"), "0.6");
    EXPECT_FALSE(a_try.end_unless(model::connection_of(live, "")));
    EXPECT_EQ(a_try.values.size(), 2u);

    // The differences offered for writing come from the try, so they go when it ends.
    const JsonValue base = parse(kNight);
    EXPECT_EQ(model::tried_differences(base, a_try.values).size(), 2u);
    EXPECT_TRUE(a_try.end_unless(model::connection_of(gone, "")));   // the game left
    EXPECT_TRUE(a_try.values.empty());
    EXPECT_TRUE(model::tried_differences(base, a_try.values).empty());

    // The same game back on another connection no longer shows what was tried before.
    a_try.took(7, {{"look.exposure", "0.6"}});
    EXPECT_TRUE(a_try.end_unless(model::connection_of(back, "")));
    EXPECT_TRUE(a_try.values.empty());

    // Values sent on another connection start a new try; with no game there is none.
    a_try.took(7, {{"look.exposure", "0.6"}});
    a_try.took(9, {{"fx.rain", "true"}});
    ASSERT_EQ(a_try.values.size(), 1u);
    EXPECT_EQ(a_try.values.count("fx.rain"), 1u);
    a_try.clear();
    EXPECT_EQ(a_try.conn, 0u);
    a_try.took(0, {{"look.exposure", "0.6"}});
    EXPECT_TRUE(a_try.values.empty());
}

TEST(StudioSituationModel, AGameOnAnotherVersionOfTheDefinitionsIsPointedOut) {
    const JsonValue saved = parse(R"({"configured": true, "set_hash": "bb"})");
    const JsonValue live  = parse(R"({"games": [{"app": "harbor-demo", "conn": 7, "set_hash": "aa"},
                                                {"app": "second", "conn": 8, "set_hash": "bb"}]})");
    const std::string line = model::stale_set_line(saved, live, "");
    EXPECT_NE(line.find("harbor-demo"), std::string::npos);
    EXPECT_NE(line.find("aa"), std::string::npos);
    EXPECT_NE(line.find("bb"), std::string::npos);
    EXPECT_NE(line.find("定義を読み直す"), std::string::npos);

    EXPECT_TRUE(model::stale_set_line(saved, live, "second").empty());                         // the same version
    EXPECT_TRUE(model::stale_set_line(saved, parse(R"({"games": []})"), "").empty());          // no game
    EXPECT_TRUE(model::stale_set_line(parse(R"({"configured": true})"), live, "").empty());    // nothing to compare with
    EXPECT_TRUE(model::stale_set_line(saved, parse(R"({"games": [{"app": "old", "conn": 3}]})"), "").empty());
}

TEST(StudioSituationModel, ConditionAndReportText) {
    const auto lines = model::condition_lines(parse(kNight).find("when") != nullptr ? *parse(kNight).find("when") : JsonValue());
    ASSERT_EQ(lines.size(), 3u);
    EXPECT_EQ(lines[0].rfind("all", 0), 0u);
    EXPECT_EQ(lines[1], "  area.name eq harbor");
    EXPECT_EQ(lines[2], "  clock.hour ge 19");

    const std::string line = model::report_line(parse(
        R"({"type": "stage_report", "phase": "done", "report": {"recipe": "harbor-night/pier", "steps": 4, "skipped": 4,
            "files_read": 0, "prepare_ms": 1.5, "apply_ms": 0.25, "failures": []}})"));
    EXPECT_NE(line.find("harbor-night/pier"), std::string::npos);
    EXPECT_NE(line.find("4"), std::string::npos);
    EXPECT_NE(line.find("1.5"), std::string::npos);

    EXPECT_EQ(model::value_text(JsonValue::make_number(0.5)), "0.5");
    EXPECT_EQ(model::value_text(JsonValue::make_bool(true)), "true");
    EXPECT_TRUE(model::typed_value("number", "1e2").has_value());
    EXPECT_FALSE(model::typed_value("number", "1x").has_value());
    EXPECT_FALSE(model::typed_value("bool", "yes").has_value());
}
