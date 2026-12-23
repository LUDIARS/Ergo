// The "situation" plugin and the running game: what `GET live` shows, the relay that waits for
// the game's ack within its time limit and writes no file, and the answers when the game is not
// connected or cannot do the operation.
#include "situation_test_support.h"
#include "../../tools/studio/views/situation_view_model.h"

#include <gtest/gtest.h>

#include <chrono>

using namespace ergo::studio;
using namespace situation_test;
namespace model = ergo::studio::views::situation_model;

// ---- the running game ---------------------------------------------------------------------------

TEST(StudioSituation, LiveShowsGamesStateAndReports) {
    const Project   project("live");
    SituationPlugin p(project.profiles(), studio_test::quiet());
    EXPECT_EQ(size_at(get_json(p, "/api/live"), "games"), 0u);
    const uint64_t at_start = p.live_revision();

    Game game = connect(p, 7, "harbor-demo", kAllCaps);
    EXPECT_GT(p.live_revision(), at_start);
    game.say(R"({"type": "state", "layers": [{"layer": "place", "active": "harbor-night", "candidate": "", "pinned": ""}],
        "facts": [{"fact": "area.name", "value": "harbor", "override": false}], "values": {"look.exposure": -0.6}})");
    for (int i = 0; i < 25; ++i) {
        game.say(R"({"type": "stage_report", "phase": "done", "report": {"recipe": "harbor-night/pier", "steps": )" +
                 std::to_string(i) + R"(, "files_read": 0}})");
    }
    game.say("not json");
    game.say(R"({"type": "something-else"})");

    const JsonValue live = get_json(p, "/api/live");
    ASSERT_EQ(size_at(live, "games"), 1u);
    const JsonValue& shown = live.find("games")->a->front();
    EXPECT_EQ(text_at(shown, "app"), "harbor-demo");
    EXPECT_EQ(text_at(shown, "set_hash"), "00ff");
    EXPECT_EQ(size_at(shown, "caps"), 6u);
    EXPECT_EQ(text_at(shown.find("state")->find("layers")->a->front(), "active"), "harbor-night");
    ASSERT_EQ(size_at(shown, "reports"), 20u);   // the last 20 of 25
    EXPECT_EQ(number_at(*shown.find("reports")->a->back().find("report"), "steps"), 24.0);
    EXPECT_EQ(text_at(*live.find("requires"), "fact"), "pin");
    EXPECT_EQ(number_at(parse(call(p, get("/api/health")).body), "games"), 1.0);

    // A connection that never said hello is not a game.
    Game silent;
    silent.conn = std::make_shared<GameConn>(8);
    silent.h    = p.on_open(net::HttpRequest{}, silent.conn);
    silent.say(R"({"type": "state", "layers": []})");
    EXPECT_EQ(size_at(get_json(p, "/api/live"), "games"), 1u);

    game.h.on_close();
    EXPECT_EQ(size_at(get_json(p, "/api/live"), "games"), 0u);
}

TEST(StudioSituation, RelayWaitsForTheAckAndWritesNoFile) {
    const Project   project("relay");
    SituationPlugin p(project.profiles(), studio_test::quiet());
    Game            game = connect(p, 1, "harbor-demo", kAllCaps);
    ack_all(game, true);
    const std::string definition_before = read(project.dir() / "situations" / "harbor-night.situation.json");

    auto done = call(p, post("/api/live/pin", R"({"layer": "place", "id": "harbor-night"})"));
    ASSERT_EQ(done.status, 200);
    EXPECT_EQ(text_at(parse(done.body), "app"), "harbor-demo");
    ASSERT_EQ(game.conn->sent.size(), 1u);
    EXPECT_EQ(text_at(game.conn->sent[0], "type"), "pin");
    EXPECT_EQ(text_at(game.conn->sent[0], "layer"), "place");
    EXPECT_EQ(text_at(game.conn->sent[0], "id"), "harbor-night");
    EXPECT_GT(number_at(game.conn->sent[0], "seq"), 0.0);

    // A try goes to the game and nowhere else.
    ASSERT_EQ(call(p, post("/api/live/preview", R"({"app": "harbor-demo", "values": {"look.exposure": 1.5}})")).status, 200);
    EXPECT_EQ(text_at(game.conn->sent[1], "type"), "preview");
    EXPECT_EQ(number_at(*game.conn->sent[1].find("values"), "look.exposure"), 1.5);
    EXPECT_EQ(read(project.dir() / "situations" / "harbor-night.situation.json"), definition_before);

    ASSERT_EQ(call(p, post("/api/live/fact", R"({"facts": {"clock.hour": 23}})")).status, 200);
    EXPECT_EQ(text_at(game.conn->sent[2], "type"), "fact_override");
    ASSERT_EQ(call(p, post("/api/live/fact", R"({"clear": ["clock.hour"]})")).status, 200);
    EXPECT_EQ(text_at(game.conn->sent[3], "type"), "fact_clear");
    EXPECT_EQ(size_at(game.conn->sent[3], "facts"), 1u);

    // stage: the Studio reads the saved recipe and sends its content.
    ASSERT_EQ(call(p, post("/api/live/stage", R"({"id": "harbor-night/pier"})")).status, 200);
    EXPECT_EQ(text_at(game.conn->sent[4], "type"), "stage");
    EXPECT_EQ(text_at(*game.conn->sent[4].find("recipe"), "title"), "On the pier");
    EXPECT_EQ(call(p, post("/api/live/stage", R"({"id": "harbor-night/nothing"})")).status, 400);
    EXPECT_EQ(call(p, post("/api/live/stage", R"({"id": "../../escaped"})")).status, 400);
    EXPECT_EQ(game.conn->sent.size(), 5u);   // nothing was sent for the two refusals

    for (const char* op : {"unpin", "preview_clear", "stage_clear", "reload"}) {
        EXPECT_EQ(call(p, post(std::string("/api/live/") + op, "{}")).status, 200);
    }
    EXPECT_EQ(text_at(game.conn->sent.back(), "type"), "reload");
    EXPECT_EQ(call(p, post("/api/live/dance", "{}")).status, 404);
}

TEST(StudioSituation, CaptureReturnsTheRecipeWithoutSavingIt) {
    const Project   project("capture");
    SituationPlugin p(project.profiles(), studio_test::quiet());
    Game            game = connect(p, 1, "harbor-demo", kAllCaps);
    const net::WsHandlers h = game.h;
    game.conn->answer = [h](const JsonValue& frame) {
        const std::string seq = jsonm::serialize(*frame.find("seq"));
        h.on_text(R"({"type": "ack", "seq": )" + seq + R"(, "ok": true, "error": ""})");
        h.on_text(R"({"type": "stage_captured", "seq": )" + seq +
                  R"(, "recipe": {"schema": "ergo-situation-stage-v1", "id": "harbor-night/now", "situation": "harbor-night"}})");
    };

    const auto captured = call(p, post("/api/live/capture", R"({"id": "harbor-night/now", "situation": "harbor-night"})"));
    ASSERT_EQ(captured.status, 200);
    EXPECT_EQ(text_at(game.conn->sent[0], "type"), "capture_stage");
    EXPECT_EQ(text_at(*parse(captured.body).find("recipe"), "id"), "harbor-night/now");
    // Nothing is a file until the user saves it.
    EXPECT_FALSE(fs::exists(project.dir() / "stages" / "harbor-night__now.stage.json"));
    EXPECT_EQ(size_at(get_json(p, "/api/stages"), "stages"), 1u);
}

TEST(StudioSituation, RelayTimesOutRefusesAndNoticesADisconnect) {
    const Project   project("timeout");
    SituationPlugin p(project.profiles(), studio_test::quiet(), std::chrono::milliseconds(40));
    Game            game = connect(p, 1, "harbor-demo", kAllCaps);

    // The game never answers.
    const auto started = std::chrono::steady_clock::now();
    const auto late    = call(p, post("/api/live/pin", R"({"layer": "place", "id": "harbor-night"})"));
    EXPECT_EQ(late.status, 504);
    EXPECT_EQ(text_at(parse(late.body), "reason"), "timeout");
    EXPECT_LT(std::chrono::steady_clock::now() - started, std::chrono::seconds(2));

    // An ack for another request does not answer this one.
    const net::WsHandlers h = game.h;
    game.conn->answer = [h](const JsonValue&) { h.on_text(R"({"type": "ack", "seq": 999999, "ok": true})"); };
    EXPECT_EQ(call(p, post("/api/live/reload", "{}")).status, 504);

    // The game says no.
    ack_all(game, false, "unknown situation");
    const auto no = call(p, post("/api/live/pin", R"({"layer": "place", "id": "nowhere"})"));
    EXPECT_EQ(no.status, 409);
    EXPECT_EQ(text_at(parse(no.body), "reason"), "refused");
    EXPECT_EQ(text_at(parse(no.body), "err"), "unknown situation");

    // The game leaves while the request waits.
    game.conn->answer = [h](const JsonValue&) { h.on_close(); };
    const auto gone = call(p, post("/api/live/reload", "{}"));
    EXPECT_EQ(gone.status, 409);
    EXPECT_EQ(text_at(parse(gone.body), "reason"), "refused");
    EXPECT_EQ(SituationPlugin::kAckTimeout, std::chrono::milliseconds(2000));
}

TEST(StudioSituation, NotConnectedAndUnsupportedCarryAReason) {
    const Project   project("reason");
    SituationPlugin p(project.profiles(), studio_test::quiet(), std::chrono::milliseconds(40));

    // No game.
    for (const char* op : {"pin", "unpin", "preview", "preview_clear", "fact", "stage", "stage_clear", "capture", "reload"}) {
        const auto r = call(p, post(std::string("/api/live/") + op, R"({"id": "harbor-night/pier"})"));
        EXPECT_EQ(r.status, 409);
        EXPECT_EQ(text_at(parse(r.body), "reason"), "not_connected");
        EXPECT_FALSE(text_at(parse(r.body), "err").empty());
    }

    // A game that only watches: it said hello with no capability.
    Game watcher = connect(p, 1, "harbor-view", "[]");
    ack_all(watcher, true);
    for (const char* op : {"pin", "preview", "fact", "stage", "capture", "reload"}) {
        const auto r = call(p, post(std::string("/api/live/") + op, R"({"id": "harbor-night/pier"})"));
        EXPECT_EQ(r.status, 409);
        EXPECT_EQ(text_at(parse(r.body), "reason"), "unsupported");
    }
    EXPECT_TRUE(watcher.conn->sent.empty());   // nothing reached the game

    // Two games: the request has to say which.
    Game second = connect(p, 2, "harbor-demo", kAllCaps);
    ack_all(second, true);
    EXPECT_EQ(text_at(parse(call(p, post("/api/live/reload", "{}")).body), "reason"), "not_connected");
    EXPECT_EQ(call(p, post("/api/live/reload", R"({"app": "harbor-demo"})")).status, 200);
    EXPECT_EQ(text_at(parse(call(p, post("/api/live/reload", R"({"app": "harbor-view"})")).body), "reason"), "unsupported");
    EXPECT_EQ(text_at(parse(call(p, post("/api/live/reload", R"({"app": "nobody"})")).body), "reason"), "not_connected");

    // The tab reads the same answer: a line with the reason instead of a button.
    const JsonValue live = get_json(p, "/api/live");
    EXPECT_EQ(model::blocked_reason(live, "harbor-demo", "stage"), "");
    EXPECT_NE(model::blocked_reason(live, "harbor-view", "stage").find("対応していません"), std::string::npos);
    EXPECT_NE(model::blocked_reason(live, "nobody", "stage").find("つながっていません"), std::string::npos);
    second.h.on_close();
    watcher.h.on_close();
    EXPECT_NE(model::blocked_reason(get_json(p, "/api/live"), "", "preview").find("つながっていません"), std::string::npos);
}
