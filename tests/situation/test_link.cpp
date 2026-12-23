// ergo_situation_link - the protocol with the tool, through the transport hook (no socket):
// hello, state, ack, the requests, the limits (T-7 for the requests a shipping build refuses).

#include "gtest/gtest.h"

#include "ergo/common/json_min.h"
#include "ergo/situation/link.h"
#include "ergo/situation/load.h"
#include "harbor_fixture.h"

#include <memory>
#include <string>
#include <vector>

using namespace ergo::situation;
namespace jsonm = ergo::common::jsonm;

namespace {

/// A game end: the harbor set, a runtime, a director without doors and a link on a hook.
struct Peer {
    LoadResult               loaded = harbor::load();
    Facts                    facts  = harbor::facts_at(12);
    Runtime                  runtime{loaded.set, loaded.lock};
    StageDirector            director{runtime, facts, StageHosts{}, StageRoots{}};
    Link                     link;
    std::vector<std::string> sent;

    explicit Peer(bool with_director = true) {
        link.set_app_name("harbor-demo");
        link.attach(&runtime, &facts, with_director ? &director : nullptr);
        link.set_transport([this](const std::string& frame) { sent.push_back(frame); });
    }

    static jsonm::JsonValue parse(const std::string& frame) {
        jsonm::JsonValue value;
        jsonm::parse(frame, value);
        return value;
    }

    static std::string member(const jsonm::JsonValue& value, const char* key) {
        const jsonm::JsonValue* found = value.find(key);
        return found && found->is_string() ? found->s : std::string();
    }

    /// The frames of one type, oldest first.
    std::vector<jsonm::JsonValue> frames(const std::string& type) const {
        std::vector<jsonm::JsonValue> out;
        for (const std::string& frame : sent) {
            jsonm::JsonValue value = parse(frame);
            if (value.is_object() && member(value, "type") == type) out.push_back(std::move(value));
        }
        return out;
    }

    jsonm::JsonValue last(const std::string& type) const {
        const std::vector<jsonm::JsonValue> all = frames(type);
        return all.empty() ? jsonm::JsonValue::make_object() : all.back();
    }

    /// The ack that answers `seq` ("" when none): "ok" or "error: <text>".
    std::string ack(double seq) const {
        for (const jsonm::JsonValue& frame : frames("ack")) {
            const jsonm::JsonValue* s = frame.find("seq");
            if (!s || !s->is_number() || s->n != seq) continue;
            const jsonm::JsonValue* ok = frame.find("ok");
            return ok && ok->is_bool() && ok->b ? "ok" : "error: " + member(frame, "error");
        }
        return "";
    }

    bool acked(double seq) const { return ack(seq) == "ok"; }
    bool refused(double seq) const { return ack(seq).rfind("error", 0) == 0; }

    std::string active(const std::string& layer) const {
        for (const LayerSnapshot& item : runtime.snapshot().layers) {
            if (item.layer == layer) return item.active;
        }
        return "?";
    }

    static bool has_cap(const jsonm::JsonValue& hello, const std::string& cap) {
        const jsonm::JsonValue* caps = hello.find("caps");
        if (!caps || !caps->is_array() || !caps->a) return false;
        for (const jsonm::JsonValue& item : *caps->a) {
            if (item.is_string() && item.s == cap) return true;
        }
        return false;
    }
};

const char* kStageFrame = R"JSON({"type":"stage","seq":21,"recipe":{
    "schema":"ergo-situation-stage-v1","id":"harbor-night/quiet","situation":"harbor-night",
    "facts":{"area.name":"harbor","clock.hour":23},"assets":[],"pin":true}})JSON";

} // namespace

TEST(SituationLink, HelloSaysWhoAndWhatThisGameCanDo) {
    Peer peer;
    ASSERT_EQ(peer.sent.size(), 1u);   // installing the transport counts as a connection opening
    const jsonm::JsonValue hello = Peer::parse(peer.sent[0]);
    EXPECT_EQ(Peer::member(hello, "type"), "hello");
    EXPECT_EQ(Peer::member(hello, "app"), "harbor-demo");
    ASSERT_TRUE(hello.find("proto") != nullptr);
    EXPECT_DOUBLE_EQ(hello.find("proto")->n, 1.0);
    EXPECT_EQ(Peer::member(hello, "set_hash"), set_hash(*peer.loaded.set, peer.loaded.lock.get()));
    // T-7: a shipping build offers nothing that changes the game.
    EXPECT_EQ(Peer::has_cap(hello, "pin"), dev_build());
    EXPECT_EQ(Peer::has_cap(hello, "preview"), dev_build());
    EXPECT_EQ(Peer::has_cap(hello, "stage"), dev_build());
    EXPECT_EQ(Peer::has_cap(hello, "capture"), dev_build());
    EXPECT_FALSE(Peer::has_cap(hello, "goto"));     // the director has no go-to door
    EXPECT_FALSE(Peer::has_cap(hello, "reload"));
    EXPECT_TRUE(peer.link.is_connected());
    EXPECT_FALSE(peer.link.connect());              // the hook replaces the socket

    // Without a director staging is not offered.
    Peer plain(/*with_director=*/false);
    EXPECT_FALSE(Peer::has_cap(Peer::parse(plain.sent[0]), "stage"));
}

TEST(SituationLink, StateIsSentWhenItChanges) {
    Peer peer;
    peer.runtime.tick(peer.facts, 16);
    EXPECT_EQ(peer.link.poll(), 0u);
    ASSERT_EQ(peer.frames("state").size(), 1u);
    const jsonm::JsonValue state = peer.last("state");
    const jsonm::JsonValue* layers = state.find("layers");
    ASSERT_TRUE(layers && layers->is_array() && layers->a);
    ASSERT_EQ(layers->a->size(), 3u);
    EXPECT_EQ(Peer::member((*layers->a)[0], "layer"), "place");
    EXPECT_EQ(Peer::member((*layers->a)[0], "active"), "harbor-day");
    const jsonm::JsonValue* values = state.find("values");
    ASSERT_TRUE(values && values->is_object());
    ASSERT_TRUE(values->find("look.exposure") != nullptr);
    EXPECT_DOUBLE_EQ(values->find("look.exposure")->n, 0.2);
    EXPECT_EQ(Peer::member(*values, "look.lut"), "day_warm");
    const jsonm::JsonValue* facts = state.find("facts");
    ASSERT_TRUE(facts && facts->is_array() && facts->a);
    EXPECT_EQ(facts->a->size(), 2u);
    EXPECT_EQ(Peer::member(state, "stage"), "idle");
    EXPECT_TRUE(state.find("truncated") == nullptr);
    // Which definitions hold, and what the others miss.
    const jsonm::JsonValue* definitions = state.find("definitions");
    ASSERT_TRUE(definitions && definitions->is_array() && definitions->a);
    bool saw_rain = false;
    for (const jsonm::JsonValue& def : *definitions->a) {
        if (Peer::member(def, "id") != "rain") continue;
        saw_rain = true;
        EXPECT_EQ(Peer::member(def, "when"), "unknown");
        const jsonm::JsonValue* missing = def.find("missing");
        ASSERT_TRUE(missing && missing->is_array() && missing->a);
        ASSERT_EQ(missing->a->size(), 1u);
        EXPECT_EQ((*missing->a)[0].s, "weather.kind");
    }
    EXPECT_TRUE(saw_rain);

    // The second tick only clears the `changed` list; after that nothing changes and nothing is sent.
    peer.runtime.tick(peer.facts, 16);
    peer.link.poll();
    const std::size_t settled = peer.frames("state").size();
    peer.runtime.tick(peer.facts, 16);
    peer.link.poll();
    EXPECT_EQ(peer.frames("state").size(), settled);

    peer.facts.set("clock.hour", Value::number(23));
    peer.runtime.tick(peer.facts, 16);
    peer.link.poll();
    EXPECT_EQ(peer.frames("state").size(), settled + 1);
}

TEST(SituationLink, PinAndUnpin) {
    Peer peer;
    peer.runtime.tick(peer.facts, 16);
    EXPECT_TRUE(peer.link.receive(R"({"type":"pin","seq":1,"layer":"place","id":"harbor-night"})"));
    // Queued only: nothing is applied on the receiving thread.
    EXPECT_EQ(peer.ack(1), "");
    peer.runtime.tick(peer.facts, 16);
    EXPECT_EQ(peer.active("place"), "harbor-day");

    if (!dev_build()) {
        EXPECT_EQ(peer.link.poll(), 0u);
        EXPECT_TRUE(peer.refused(1));
        peer.runtime.tick(peer.facts, 16);
        EXPECT_EQ(peer.active("place"), "harbor-day");
        return;
    }
    EXPECT_EQ(peer.link.poll(), 1u);
    EXPECT_TRUE(peer.acked(1));
    peer.runtime.tick(peer.facts, 16);
    EXPECT_EQ(peer.active("place"), "harbor-night");
    peer.link.poll();
    const jsonm::JsonValue state = peer.last("state");
    EXPECT_EQ(Peer::member((*state.find("layers")->a)[0], "pinned"), "harbor-night");

    peer.link.receive(R"({"type":"pin","seq":2,"layer":"place","id":"rain"})");      // another layer's
    peer.link.receive(R"({"type":"pin","seq":3,"layer":"sky","id":"harbor-day"})");  // no such layer
    peer.link.receive(R"({"type":"unpin","seq":4,"layer":"place"})");
    EXPECT_EQ(peer.link.poll(), 1u);
    EXPECT_TRUE(peer.refused(2));
    EXPECT_TRUE(peer.refused(3));
    EXPECT_TRUE(peer.acked(4));
    peer.runtime.tick(peer.facts, 16);
    EXPECT_EQ(peer.active("place"), "harbor-day");

    // `unpin` without a layer releases every pin.
    peer.link.receive(R"({"type":"pin","seq":5,"layer":"weather","id":"fog"})");
    peer.link.receive(R"({"type":"unpin","seq":6})");
    EXPECT_EQ(peer.link.poll(), 2u);
    peer.runtime.tick(peer.facts, 16);
    EXPECT_EQ(peer.active("weather"), "");
}

TEST(SituationLink, PreviewAndFactOverrides) {
    if (!dev_build()) return;
    Peer peer;
    peer.runtime.tick(peer.facts, 16);
    peer.link.receive(R"({"type":"preview","seq":1,"values":{"look.exposure":1.5,"look.lut":"trial"}})");
    EXPECT_EQ(peer.link.poll(), 1u);
    peer.runtime.tick(peer.facts, 16);
    EXPECT_DOUBLE_EQ(peer.runtime.directive().values[0].value.n, 1.5);
    EXPECT_EQ(peer.runtime.directive().values[1].value.s, "trial");

    // One bad entry: the good ones apply, the ack names the refused key.
    peer.link.receive(R"({"type":"preview","seq":2,"values":{"look.exposure":2,"look.nope":1}})");
    EXPECT_EQ(peer.link.poll(), 0u);
    EXPECT_TRUE(peer.ack(2).find("look.nope") != std::string::npos);
    peer.link.receive(R"({"type":"preview","seq":3,"values":[1,2]})");
    peer.link.poll();
    EXPECT_TRUE(peer.refused(3));

    peer.link.receive(R"({"type":"preview_clear","seq":4})");
    EXPECT_EQ(peer.link.poll(), 1u);
    peer.runtime.tick(peer.facts, 16);
    EXPECT_DOUBLE_EQ(peer.runtime.directive().values[0].value.n, 0.2);

    // Fact overrides win over what the game publishes, and show as such in `state`.
    peer.link.receive(R"({"type":"fact_override","seq":5,"facts":{"clock.hour":23,"weather.kind":"rain"}})");
    EXPECT_EQ(peer.link.poll(), 1u);
    EXPECT_TRUE(peer.facts.is_overridden("clock.hour"));
    peer.runtime.tick(peer.facts, 16);
    EXPECT_EQ(peer.active("place"), "harbor-night");
    EXPECT_EQ(peer.active("weather"), "rain");
    peer.link.poll();
    bool flagged = false;
    const jsonm::JsonValue state = peer.last("state");
    for (const jsonm::JsonValue& fact : *state.find("facts")->a) {
        if (Peer::member(fact, "fact") != "clock.hour") continue;
        flagged = fact.find("override")->b;
        EXPECT_DOUBLE_EQ(fact.find("value")->n, 23.0);
    }
    EXPECT_TRUE(flagged);

    peer.link.receive(R"({"type":"fact_clear","seq":6,"facts":["weather.kind"]})");
    peer.link.poll();
    EXPECT_FALSE(peer.facts.is_overridden("weather.kind"));
    EXPECT_TRUE(peer.facts.is_overridden("clock.hour"));
    peer.link.receive(R"({"type":"fact_clear","seq":7})");   // no list: all of them
    peer.link.poll();
    EXPECT_TRUE(peer.facts.overrides().empty());
    EXPECT_TRUE(peer.acked(6));
    EXPECT_TRUE(peer.acked(7));
}

TEST(SituationLink, BadFramesAreAnsweredAndNotApplied) {
    Peer peer;
    const std::size_t before = peer.frames("ack").size();
    EXPECT_FALSE(peer.link.receive("{ this is not json"));
    EXPECT_FALSE(peer.link.receive("[1,2,3]"));
    EXPECT_FALSE(peer.link.receive(R"({"type":"format_disk","seq":9})"));
    EXPECT_FALSE(peer.link.receive(R"({"seq":10})"));
    // Over 1 MiB: refused before it is parsed.
    std::string big = R"({"type":"pin","seq":11,"layer":"place","id":"harbor-night","pad":")";
    big += std::string(Link::kMaxFrameBytes, 'a') + "\"}";
    EXPECT_FALSE(peer.link.receive(big));
    EXPECT_EQ(peer.frames("ack").size(), before + 5);
    EXPECT_TRUE(peer.refused(9));
    EXPECT_TRUE(peer.refused(10));
    EXPECT_EQ(peer.link.poll(), 0u);   // nothing was queued

    // A recipe that names a file outside the scene root is refused by the director.
    peer.link.receive(R"({"type":"stage","seq":12,"recipe":{"schema":"ergo-situation-stage-v1","id":"out",
        "scenes":[{"file":"../../outside.scene.json"}]}})");
    // A recipe that is not a recipe.
    peer.link.receive(R"({"type":"stage","seq":13,"recipe":{"id":"x"}})");
    peer.link.receive(R"({"type":"stage","seq":14})");
    peer.link.receive(R"({"type":"capture_stage","seq":15,"id":"../escape"})");
    EXPECT_EQ(peer.link.poll(), 0u);
    EXPECT_TRUE(peer.refused(12));
    EXPECT_TRUE(peer.refused(13));
    EXPECT_TRUE(peer.refused(14));
    EXPECT_TRUE(peer.refused(15));
    EXPECT_EQ(peer.director.report_serial(), 0u);
}

TEST(SituationLink, TheQueueIsBounded) {
    Peer peer;
    for (std::size_t i = 0; i < Link::kMaxQueued; ++i) {
        ASSERT_TRUE(peer.link.receive(R"({"type":"preview_clear","seq":1})"));
    }
    EXPECT_FALSE(peer.link.receive(R"({"type":"preview_clear","seq":2})"));
    EXPECT_TRUE(peer.refused(2));
    peer.link.poll();
    // Drained: there is room again.
    EXPECT_TRUE(peer.link.receive(R"({"type":"preview_clear","seq":3})"));
}

TEST(SituationLink, StageCaptureAndClear) {
    if (!dev_build()) return;
    Peer peer;
    peer.runtime.tick(peer.facts, 16);
    ASSERT_TRUE(peer.link.receive(kStageFrame));
    EXPECT_EQ(peer.link.poll(), 1u);
    EXPECT_TRUE(peer.acked(21));
    // Accepted, not applied yet: that happens at the director's tick boundary.
    EXPECT_TRUE(peer.frames("stage_report").empty());
    EXPECT_TRUE(peer.facts.overrides().empty());
    EXPECT_EQ(Peer::member(peer.last("state"), "stage"), "preparing");

    peer.director.tick_boundary();
    peer.runtime.tick(peer.facts, 16);
    peer.link.poll();
    ASSERT_EQ(peer.frames("stage_report").size(), 1u);
    const jsonm::JsonValue report = peer.last("stage_report");
    EXPECT_EQ(Peer::member(report, "phase"), "applied");
    ASSERT_TRUE(report.find("report") != nullptr);
    EXPECT_EQ(Peer::member(*report.find("report"), "recipe"), "harbor-night/quiet");
    EXPECT_DOUBLE_EQ(report.find("report")->find("files_read")->n, 0.0);
    EXPECT_EQ(peer.active("place"), "harbor-night");
    EXPECT_EQ(Peer::member(peer.last("state"), "stage"), "applied");

    // The same report is not sent twice.
    peer.link.poll();
    EXPECT_EQ(peer.frames("stage_report").size(), 1u);

    // Capture: the answer carries the recipe as content, never a file location.
    peer.link.receive(R"({"type":"capture_stage","seq":22,"id":"harbor-night/captured"})");
    EXPECT_EQ(peer.link.poll(), 1u);
    ASSERT_EQ(peer.frames("stage_captured").size(), 1u);
    const jsonm::JsonValue captured = peer.last("stage_captured");
    EXPECT_DOUBLE_EQ(captured.find("seq")->n, 22.0);
    const jsonm::JsonValue* recipe = captured.find("recipe");
    ASSERT_TRUE(recipe && recipe->is_object());
    EXPECT_EQ(Peer::member(*recipe, "id"), "harbor-night/captured");
    EXPECT_EQ(Peer::member(*recipe, "situation"), "harbor-night");
    EXPECT_EQ(Peer::member(*recipe, "schema"), "ergo-situation-stage-v1");
    ASSERT_TRUE(recipe->find("facts") != nullptr);
    EXPECT_EQ(Peer::member(*recipe->find("facts"), "area.name"), "harbor");

    peer.link.receive(R"({"type":"stage_clear","seq":23})");
    EXPECT_EQ(peer.link.poll(), 1u);
    peer.director.tick_boundary();
    peer.link.poll();
    ASSERT_EQ(peer.frames("stage_report").size(), 2u);
    EXPECT_TRUE(peer.last("stage_report").find("report")->find("cleared")->b);
    EXPECT_TRUE(peer.facts.overrides().empty());
}

TEST(SituationLink, WithoutADirectorStagingIsRefused) {
    Peer peer(/*with_director=*/false);
    peer.link.receive(kStageFrame);
    peer.link.receive(R"({"type":"stage_clear","seq":22})");
    peer.link.receive(R"({"type":"capture_stage","seq":23,"id":"x"})");
    EXPECT_EQ(peer.link.poll(), 0u);
    EXPECT_TRUE(peer.refused(21));
    EXPECT_TRUE(peer.refused(22));
    EXPECT_TRUE(peer.refused(23));
    EXPECT_EQ(Peer::member(peer.last("state"), "stage"), "none");
}

TEST(SituationLink, ReloadRunsTheHostsFunctionAndAnnouncesAgain) {
    Peer peer;
    peer.link.receive(R"({"type":"reload","seq":1})");
    EXPECT_EQ(peer.link.poll(), 0u);
    EXPECT_TRUE(peer.refused(1));   // no reload function yet

    int  calls = 0;
    bool fail  = false;
    peer.link.set_reload([&](std::string& err) {
        ++calls;
        if (fail) err = "situations/rain.situation.json: SIT-C09";
        return !fail;
    });
    // The capability is announced.
    EXPECT_TRUE(Peer::has_cap(peer.last("hello"), "reload"));
    const std::size_t hellos = peer.frames("hello").size();

    peer.link.receive(R"({"type":"reload","seq":2})");
    EXPECT_EQ(peer.link.poll(), 1u);
    EXPECT_EQ(calls, 1);
    EXPECT_TRUE(peer.acked(2));
    EXPECT_EQ(peer.frames("hello").size(), hellos + 1);   // with the hash of what is loaded now

    fail = true;
    peer.link.receive(R"({"type":"reload","seq":3})");
    EXPECT_EQ(peer.link.poll(), 0u);
    EXPECT_TRUE(peer.ack(3).find("SIT-C09") != std::string::npos);
}

TEST(SituationLink, ALargeStateIsCut) {
    Peer peer;
    const std::string pad(400, 'x');
    for (int i = 0; i < 1000; ++i) peer.facts.set("pad.fact." + std::to_string(i), Value::text(pad));
    peer.runtime.tick(peer.facts, 16);
    peer.link.poll();
    ASSERT_FALSE(peer.frames("state").empty());
    EXPECT_LE(peer.sent.back().size(), Link::kMaxStateBytes);
    const jsonm::JsonValue state = peer.last("state");
    ASSERT_TRUE(state.find("truncated") != nullptr);
    EXPECT_TRUE(state.find("truncated")->b);
    EXPECT_LT(state.find("facts")->a->size(), 1002u);
    // The layers and values are still complete.
    EXPECT_EQ(state.find("layers")->a->size(), 3u);
}

TEST(SituationLink, NothingAttachedAnswersWithAnError) {
    Link                     link;
    std::vector<std::string> sent;
    link.set_transport([&sent](const std::string& frame) { sent.push_back(frame); });
    ASSERT_EQ(sent.size(), 1u);   // hello, with no capability
    EXPECT_TRUE(link.receive(R"({"type":"pin","seq":1,"layer":"place","id":"harbor-night"})"));
    EXPECT_EQ(link.poll(), 0u);
    ASSERT_EQ(sent.size(), 2u);   // the ack; no state without a runtime
    EXPECT_TRUE(sent[1].find("\"ok\":false") != std::string::npos);

    // Removing the hook stops the frames.
    link.set_transport(nullptr);
    EXPECT_FALSE(link.is_connected());
    link.poll();
    EXPECT_EQ(sent.size(), 2u);
}
