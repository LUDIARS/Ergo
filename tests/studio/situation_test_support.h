#pragma once
/// What the tests of the "situation" plugin share: a project folder with a small set, requests the
/// plugin's routes take, and a game on /situation/ws that answers inside send_text().
/// The names in the fixtures (a harbor, a pier) are made up.
#include "../../tools/studio/plugins/situation/situation_plugin.h"

#include "fake_ws.h"

#include <atomic>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace situation_test {

namespace fs    = std::filesystem;
namespace jsonm = ergo::common::jsonm;
namespace net   = ergo::studio::net;
namespace plugins = ergo::studio::plugins;
using ergo::studio::plugins::situation::SituationPlugin;
using studio_test::JsonValue;

inline fs::path fresh_dir(const std::string& tag) {
    static std::atomic<int> n{0};
    const fs::path dir = fs::temp_directory_path() / ("ergo-situation-" + tag + "-" + std::to_string(++n));
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir);
    return dir;
}

inline std::string read(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    std::ostringstream s;
    s << in.rdbuf();
    return s.str();
}

inline void write(const fs::path& p, const std::string& text) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << text;
}

inline JsonValue parse(const std::string& text) {
    JsonValue v;
    jsonm::parse(text, v);
    return v;
}

inline std::string text_at(const JsonValue& v, const char* key) {
    const JsonValue* f = v.find(key);
    return f != nullptr ? f->as_string() : std::string();
}

inline double number_at(const JsonValue& v, const char* key) {
    const JsonValue* f = v.find(key);
    return f != nullptr ? f->as_number() : -1.0;
}

inline std::size_t size_at(const JsonValue& v, const char* key) {
    const JsonValue* f = v.find(key);
    return f != nullptr && f->is_array() ? f->a->size() : 0;
}

inline const char* const kNight = R"({
  "schema": "ergo-situation-v1", "id": "harbor-night", "title": "Harbor at night", "layer": "place", "priority": 10,
  "describe": {"summary": "Night at the harbor", "tags": ["harbor", "night"]},
  "when": {"all": [{"fact": "area.name", "op": "eq", "value": "harbor"}, {"fact": "clock.hour", "op": "ge", "value": 19}]},
  "needs": [{"id": "amb", "asset": "asset:harbor-night/ambience", "kind": "sound.ambience"}],
  "channels": {"look": {"values": {"look.exposure": -0.6}}},
  "studio_note": "kept as it is"
})";

inline const char* const kPier = R"({
  "schema": "ergo-situation-stage-v1", "id": "harbor-night/pier", "situation": "harbor-night", "title": "On the pier",
  "scenes": [{"file": "harbor.scene.json"}], "facts": {"area.name": "harbor", "clock.hour": 23}
})";

/// A project folder with a small situation set, one scene file and one asset file.
struct Project {
    fs::path root;

    explicit Project(const std::string& tag) : root(fresh_dir(tag)) {
        const fs::path dir = root / "data" / "situation";
        write(dir / "set.json", R"({"schema": "ergo-situation-set-v1", "unit": "tick",
            "layers": [{"id": "place", "title": "Place"}, {"id": "weather", "title": "Weather"}]})");
        write(dir / "keys.json", R"({"schema": "ergo-situation-keys-v1", "keys": [
            {"key": "look.exposure", "channel": "look", "type": "number", "min": -4, "max": 4, "default": 0, "blend": "linear"},
            {"key": "fx.rain", "channel": "look", "type": "bool", "default": false},
            {"key": "sound.music.state", "channel": "sound", "type": "string", "default": ""}]})");
        write(dir / "facts.json", R"({"schema": "ergo-situation-facts-v1", "facts": [
            {"fact": "area.name", "type": "string", "source": "host"},
            {"fact": "clock.hour", "type": "number", "source": "host"}]})");
        write(dir / "assets.lock.json", R"({"schema": "ergo-situation-assets-lock-v1", "entries": []})");
        write(dir / "situations" / "harbor-night.situation.json", kNight);
        write(dir / "stages" / "harbor-night__pier.stage.json", kPier);
        write(root / "data" / "harbor.scene.json", "{}");
        write(root / "assets" / "audio" / "harbor_night_loop.bin", "loop");
    }

    fs::path dir() const { return root / "data" / "situation"; }

    std::shared_ptr<plugins::FixedProfiles> profiles(bool with_situation = true) const {
        plugins::ProfileSet     set;
        plugins::WorkspaceProfile p;
        p.name = "harbor";
        p.root = root;
        if (with_situation) {
            p.situation.dir    = dir();
            p.situation.scenes = root / "data";
            p.situation.assets = root / "assets";
        }
        set.profiles.push_back(p);
        return std::make_shared<plugins::FixedProfiles>(set);
    }
};

inline net::HttpRequest get(const std::string& path_and_query) {
    net::HttpRequest r;
    r.method = "GET";
    const auto q = path_and_query.find('?');
    r.path = "/situation" + path_and_query.substr(0, q);
    std::size_t start = q == std::string::npos ? path_and_query.size() : q + 1;
    while (start < path_and_query.size()) {
        const auto        end  = path_and_query.find('&', start);
        const std::string pair = path_and_query.substr(start, end == std::string::npos ? std::string::npos : end - start);
        const auto        eq   = pair.find('=');
        r.query[pair.substr(0, eq)] = eq == std::string::npos ? "" : pair.substr(eq + 1);
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return r;
}

/// A POST the mutation guard lets through: a loopback Host and a JSON body.
inline net::HttpRequest post(const std::string& path, const std::string& body) {
    net::HttpRequest r;
    r.method = "POST";
    r.path   = "/situation" + path;
    r.body   = body;
    r.headers["host"]         = "localhost:5170";
    r.headers["content-type"] = "application/json";
    return r;
}

inline net::HttpResponse call(SituationPlugin& p, const net::HttpRequest& r) {
    return p.handle(r, r.path.substr(std::string("/situation").size()));
}

inline JsonValue get_json(SituationPlugin& p, const std::string& path_and_query) { return parse(call(p, get(path_and_query)).body); }

/// A game on /situation/ws that answers what the plugin sends, inside send_text().
class GameConn final : public net::IWsConnection {
public:
    explicit GameConn(uint64_t id) : id_(id) {}
    uint64_t id() const override { return id_; }
    void     close(uint16_t) override { open_ = false; }
    bool     is_open() const override { return open_; }
    void     send_text(const std::string& text) override {
        sent.push_back(parse(text));
        if (answer) answer(sent.back());
    }

    std::vector<JsonValue>                sent;     ///< the frames the plugin sent, oldest first
    std::function<void(const JsonValue&)> answer;   ///< what the game does with one of them

private:
    uint64_t id_;
    bool     open_ = true;
};

struct Game {
    std::shared_ptr<GameConn> conn;
    net::WsHandlers           h;

    /// Send one frame to the plugin as the game.
    void say(const std::string& json) const { h.on_text(json); }
};

inline Game connect(SituationPlugin& p, uint64_t id, const std::string& app, const std::string& caps) {
    Game g;
    g.conn = std::make_shared<GameConn>(id);
    g.h    = p.on_open(net::HttpRequest{}, g.conn);
    g.say(R"({"type": "hello", "app": ")" + app + R"(", "proto": 1, "caps": )" + caps + R"(, "set_hash": "00ff"})");
    return g;
}

/// Make the game acknowledge every request with `ok`.
inline void ack_all(Game& g, bool ok, const std::string& error = {}) {
    const net::WsHandlers h = g.h;
    g.conn->answer = [h, ok, error](const JsonValue& frame) {
        JsonValue ack = JsonValue::make_object();
        ack.set("type", JsonValue::make_string("ack"));
        ack.set("seq", *frame.find("seq"));
        ack.set("ok", JsonValue::make_bool(ok));
        ack.set("error", JsonValue::make_string(error));
        h.on_text(jsonm::serialize(ack));
    };
}

inline const char* const kAllCaps = R"(["pin", "preview", "stage", "capture", "goto", "reload"])";


} // namespace situation_test
