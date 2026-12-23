// ergo_situation - three-valued conditions (T-2: a missing fact never makes a condition true).

#include "gtest/gtest.h"

#include "ergo/situation/condition.h"

#include <cstdio>
#include <string>
#include <vector>

using namespace ergo::situation;

namespace {

Condition parse(const std::string& json) {
    Condition   cond;
    std::string err;
    if (!parse_condition(json, cond, err)) {
        // The EXPECT macros cannot be used in a function that returns a value.
        std::printf("  parse_condition failed: %s\n  %s\n", err.c_str(), json.c_str());
        testing::failCount()++;
    }
    return cond;
}

Tri eval(const std::string& json, const Facts& facts, std::vector<std::string>* missing = nullptr) {
    return evaluate(parse(json), facts, missing);
}

/// A leaf that is True / False / Unknown on demand: "t" is set true, "f" false, "u" is absent.
const char* leaf(Tri value) {
    switch (value) {
        case Tri::True:    return R"({"fact":"t","op":"eq","value":true})";
        case Tri::False:   return R"({"fact":"f","op":"eq","value":true})";
        case Tri::Unknown: return R"({"fact":"u","op":"eq","value":true})";
    }
    return "";
}

Facts table_facts() {
    Facts facts;
    facts.set("t", Value::boolean(true));
    facts.set("f", Value::boolean(false));
    return facts;
}

/// Nest `depth` levels of {"not": ...} around a leaf.
std::string nested_not(std::size_t depth) {
    std::string json = leaf(Tri::True);
    for (std::size_t i = 0; i < depth; ++i) json = "{\"not\":" + json + "}";
    return json;
}

} // namespace

TEST(SituationCondition, AllAnyNotFollowTheThreeValuedTable) {
    const Facts facts    = table_facts();
    const Tri   values[] = {Tri::False, Tri::True, Tri::Unknown};
    for (const Tri a : values) {
        for (const Tri b : values) {
            const std::string pair = std::string("[") + leaf(a) + "," + leaf(b) + "]";
            Tri all = Tri::True;
            if (a == Tri::False || b == Tri::False) all = Tri::False;
            else if (a == Tri::Unknown || b == Tri::Unknown) all = Tri::Unknown;
            Tri any = Tri::False;
            if (a == Tri::True || b == Tri::True) any = Tri::True;
            else if (a == Tri::Unknown || b == Tri::Unknown) any = Tri::Unknown;
            EXPECT_TRUE(eval("{\"all\":" + pair + "}", facts) == all);
            EXPECT_TRUE(eval("{\"any\":" + pair + "}", facts) == any);
        }
        Tri inverted = Tri::Unknown;
        if (a == Tri::True) inverted = Tri::False;
        if (a == Tri::False) inverted = Tri::True;
        EXPECT_TRUE(eval(std::string("{\"not\":") + leaf(a) + "}", facts) == inverted);
    }
    // Empty lists: nothing is false / nothing is true.
    EXPECT_TRUE(eval(R"({"all":[]})", facts) == Tri::True);
    EXPECT_TRUE(eval(R"({"any":[]})", facts) == Tri::False);
}

TEST(SituationCondition, MissingFactIsUnknownAndListed) {
    Facts facts;
    facts.set("area.name", Value::text("harbor"));
    std::vector<std::string> missing;
    const std::string cond = R"({"all":[{"fact":"area.name","op":"eq","value":"harbor"},
                                         {"fact":"clock.hour","op":"ge","value":19},
                                         {"fact":"clock.hour","op":"lt","value":24},
                                         {"fact":"weather.kind","op":"ne","value":"rain"}]})";
    EXPECT_TRUE(eval(cond, facts, &missing) == Tri::Unknown);
    // Each absent fact once, in first-use order.
    ASSERT_EQ(missing.size(), 2u);
    EXPECT_EQ(missing[0], "clock.hour");
    EXPECT_EQ(missing[1], "weather.kind");

    // `ne` on an absent fact is not "true because it differs".
    EXPECT_TRUE(eval(R"({"fact":"weather.kind","op":"ne","value":"rain"})", facts) == Tri::Unknown);
    // A definite False still decides an `all`, whatever is missing.
    EXPECT_TRUE(eval(R"({"all":[{"fact":"area.name","op":"eq","value":"market"},
                                {"fact":"clock.hour","op":"ge","value":19}]})", facts) == Tri::False);
}

TEST(SituationCondition, ExistsAnswersAboutAbsence) {
    Facts facts;
    facts.set("flag", Value::boolean(false));
    std::vector<std::string> missing;
    EXPECT_TRUE(eval(R"({"fact":"flag","op":"exists"})", facts, &missing) == Tri::True);
    EXPECT_TRUE(eval(R"({"fact":"nope","op":"exists"})", facts, &missing) == Tri::False);
    EXPECT_TRUE(eval(R"({"not":{"fact":"nope","op":"exists"}})", facts, &missing) == Tri::True);
    EXPECT_TRUE(missing.empty());
}

TEST(SituationCondition, TypeMismatchIsUnknownNotConverted) {
    Facts facts;
    facts.set("hour", Value::text("23"));
    facts.set("count", Value::number(1));
    facts.set("flag", Value::boolean(true));
    facts.set("name", Value::text("b"));
    // A string that looks like a number is still a string.
    EXPECT_TRUE(eval(R"({"fact":"hour","op":"ge","value":19})", facts) == Tri::Unknown);
    EXPECT_TRUE(eval(R"({"fact":"hour","op":"eq","value":23})", facts) == Tri::Unknown);
    EXPECT_TRUE(eval(R"({"fact":"count","op":"eq","value":true})", facts) == Tri::Unknown);
    EXPECT_TRUE(eval(R"({"fact":"count","op":"eq","value":"1"})", facts) == Tri::Unknown);
    // Bools and strings have no order.
    EXPECT_TRUE(eval(R"({"fact":"flag","op":"gt","value":false})", facts) == Tri::Unknown);
    EXPECT_TRUE(eval(R"({"fact":"name","op":"lt","value":"c"})", facts) == Tri::Unknown);
    // Same type: decided.
    EXPECT_TRUE(eval(R"({"fact":"name","op":"eq","value":"b"})", facts) == Tri::True);
    EXPECT_TRUE(eval(R"({"fact":"name","op":"ne","value":"b"})", facts) == Tri::False);
    EXPECT_TRUE(eval(R"({"fact":"flag","op":"eq","value":true})", facts) == Tri::True);
}

TEST(SituationCondition, NumbersCompareExactly) {
    Facts facts;
    facts.set("x", Value::number(0.1 + 0.2));
    EXPECT_TRUE(eval(R"({"fact":"x","op":"eq","value":0.3})", facts) == Tri::False);
    EXPECT_TRUE(eval(R"({"fact":"x","op":"gt","value":0.3})", facts) == Tri::True);
    facts.set("x", Value::number(19));
    EXPECT_TRUE(eval(R"({"fact":"x","op":"ge","value":19})", facts) == Tri::True);
    EXPECT_TRUE(eval(R"({"fact":"x","op":"gt","value":19})", facts) == Tri::False);
    EXPECT_TRUE(eval(R"({"fact":"x","op":"le","value":19})", facts) == Tri::True);
    EXPECT_TRUE(eval(R"({"fact":"x","op":"lt","value":19})", facts) == Tri::False);
}

TEST(SituationCondition, InListAndHalfOpenRange) {
    Facts facts;
    facts.set("hour", Value::number(5));
    facts.set("area", Value::text("harbor"));
    const std::string range = R"({"fact":"hour","op":"in","value":{"from":5,"to":19}})";
    EXPECT_TRUE(eval(range, facts) == Tri::True);       // from is included
    facts.set("hour", Value::number(19));
    EXPECT_TRUE(eval(range, facts) == Tri::False);      // to is not
    facts.set("hour", Value::number(18.999));
    EXPECT_TRUE(eval(range, facts) == Tri::True);
    facts.set("hour", Value::text("7"));
    EXPECT_TRUE(eval(range, facts) == Tri::Unknown);    // a range needs a number

    EXPECT_TRUE(eval(R"({"fact":"area","op":"in","value":["market","harbor"]})", facts) == Tri::True);
    EXPECT_TRUE(eval(R"({"fact":"area","op":"in","value":["market","pier"]})", facts) == Tri::False);
    // No option of the fact's type: nothing to compare with.
    EXPECT_TRUE(eval(R"({"fact":"area","op":"in","value":[1,2,3]})", facts) == Tri::Unknown);
    EXPECT_TRUE(eval(R"({"fact":"nope","op":"in","value":["a"]})", facts) == Tri::Unknown);
}

TEST(SituationCondition, ParseRefusesBadShapes) {
    Condition   cond;
    std::string err;
    EXPECT_FALSE(parse_condition(R"({"fact":"x","op":"like","value":1})", cond, err));
    EXPECT_FALSE(err.empty());
    EXPECT_FALSE(parse_condition(R"({"fact":"x","op":"eq"})", cond, err));
    EXPECT_FALSE(parse_condition(R"({"fact":"x","op":"in","value":5})", cond, err));
    EXPECT_FALSE(parse_condition(R"({"fact":"x","op":"in","value":{"from":1}})", cond, err));
    EXPECT_FALSE(parse_condition(R"({"fact":"x","op":"eq","value":[1]})", cond, err));
    EXPECT_FALSE(parse_condition(R"({"all":{"fact":"x","op":"exists"}})", cond, err));
    EXPECT_FALSE(parse_condition(R"({"op":"eq","value":1})", cond, err));
    EXPECT_FALSE(parse_condition("[1,2]", cond, err));
    EXPECT_FALSE(parse_condition("{not json", cond, err));
}

TEST(SituationCondition, NestingAndNodeLimits) {
    Condition   cond;
    std::string err;
    // Depth counts the leaf: 7 wrappers + the leaf = 8 levels is the deepest allowed.
    EXPECT_TRUE(parse_condition(nested_not(kMaxConditionDepth - 1), cond, err));
    EXPECT_EQ(condition_depth(cond), kMaxConditionDepth);
    EXPECT_FALSE(parse_condition(nested_not(kMaxConditionDepth), cond, err));

    // 1 `all` node + 63 leaves = 64 nodes is allowed, one more is not.
    std::string list;
    for (std::size_t i = 0; i < kMaxConditionNodes - 1; ++i) {
        list += (i ? "," : "") + std::string(leaf(Tri::True));
    }
    EXPECT_TRUE(parse_condition("{\"all\":[" + list + "]}", cond, err));
    EXPECT_EQ(condition_node_count(cond), kMaxConditionNodes);
    EXPECT_FALSE(parse_condition("{\"all\":[" + list + "," + leaf(Tri::True) + "]}", cond, err));
}

TEST(SituationCondition, JsonRoundTripKeepsTheMeaning) {
    const std::string source = R"({"all":[{"fact":"area.name","op":"eq","value":"harbor"},
        {"any":[{"fact":"clock.hour","op":"ge","value":19},{"not":{"fact":"clock.hour","op":"ge","value":5}}]},
        {"fact":"weather.kind","op":"in","value":["rain","fog"]},
        {"fact":"clock.hour","op":"in","value":{"from":0,"to":24}},
        {"fact":"event.ferry","op":"exists"}]})";
    const Condition first = parse(source);
    const Condition again = parse(to_json(first));
    EXPECT_EQ(to_json(first), to_json(again));

    std::vector<std::string> names;
    condition_facts(again, names);
    ASSERT_EQ(names.size(), 4u);
    EXPECT_EQ(names[0], "area.name");
    EXPECT_EQ(names[1], "clock.hour");

    Facts facts;
    facts.set("area.name", Value::text("harbor"));
    facts.set("clock.hour", Value::number(3));
    facts.set("weather.kind", Value::text("fog"));
    facts.set("event.ferry", Value::boolean(false));
    EXPECT_TRUE(evaluate(first, facts) == Tri::True);
    EXPECT_TRUE(evaluate(again, facts) == Tri::True);
}
