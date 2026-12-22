#pragma once
#ifndef ERGO_LIVE_REVIEW_TEST_DATA
#define ERGO_LIVE_REVIEW_TEST_DATA "tests/live_review/data"
#endif
#ifndef ERGO_LIVE_REVIEW_TEST_TMP
#define ERGO_LIVE_REVIEW_TEST_TMP "live_review_test_tmp"
#endif
// Test doubles for the live review providers (tests only).

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <system_error>
#include <string>
#include <utility>
#include <vector>

#include "ergo/io/file.h"
#include "ergo/live_review/providers.h"
#include "ergo/live_review/task_runner.h"
#include "ergo/live_review/transport.h"

namespace lrtest {

using namespace ergo::live_review;

class FakePause final : public IPauseSource {
public:
    bool can_pause = true;
    std::set<std::uint32_t> held;
    std::uint32_t next = 1;
    double world_time = 12.345;

    std::uint32_t acquire(std::string_view) override {
        if (!can_pause) return 0;
        held.insert(next);
        return next++;
    }
    void release(std::uint32_t token) override { held.erase(token); }
    bool is_paused() const override { return !held.empty(); }
    std::size_t pause_count() const override { return held.size(); }
    double world_time_seconds() const override { return world_time; }
};

class FakeGate final : public IInputGate {
public:
    bool blocked = false;
    int  calls   = 0;
    void set_blocked(bool b) override {
        blocked = b;
        ++calls;
    }
};

class InlineRunner final : public ITaskRunner {
public:
    void post(std::function<void()> job) override { job(); }
};

/// Answers with scripted responses (the last one repeats). Records every request and whether the outbox
/// file existed when the request was sent.
class FakeTransport final : public ITransport {
public:
    std::vector<TransportResponse> script{TransportResponse{201, false, "{\"id\":\"task-1\"}", {}}};
    std::vector<TransportRequest>  requests;
    std::vector<bool>              file_existed;
    std::string                    outbox_dir;

    TransportResponse post(const TransportRequest& request) override {
        requests.push_back(request);
        if (!outbox_dir.empty()) {
            const auto key = std::string("\"clientSubmissionId\":\"");
            const auto at  = request.body.find(key);
            const std::string id = at == std::string::npos ? std::string() : request.body.substr(at + key.size(), 36);
            file_existed.push_back(ergo::io::exists(outbox_dir + "/" + id + ".json"));
        }
        const std::size_t i = requests.size() - 1;
        return script[i < script.size() ? i : script.size() - 1];
    }
};

/// Keeps the callbacks; the test delivers them.
class FakeCapture final : public IFrameCapture {
public:
    std::vector<std::function<void(std::optional<Image>)>> pending;
    void request(std::function<void(std::optional<Image>)> done) override { pending.push_back(std::move(done)); }

    static Image image(int w, int h, std::uint8_t value = 128) {
        Image img;
        img.width  = w;
        img.height = h;
        img.rgba.assign(static_cast<std::size_t>(w) * h * 4, value);
        return img;
    }
    void deliver_all(int w = 64, int h = 36) {
        auto callbacks = std::move(pending);
        pending.clear();
        for (auto& cb : callbacks) cb(image(w, h));
    }
};

/// "Encodes" into a JPEG-looking byte string of `size` bytes (or the size the test chooses per call).
class FakeEncoder final : public IShotEncoder {
public:
    std::vector<std::size_t> sizes{16};
    std::vector<int>         widths;
    std::vector<std::size_t> mark_counts;

    std::optional<Bytes> encode(const Image& image, const ShotMarks& marks) override {
        widths.push_back(image.width);
        mark_counts.push_back(marks.marks.size());
        const std::size_t i = widths.size() - 1;
        const std::size_t n = sizes[i < sizes.size() ? i : sizes.size() - 1];
        Bytes out(n, 0x11);
        if (n >= 3) {
            out[0] = 0xFF;
            out[1] = 0xD8;
            out[2] = 0xFF;
        }
        return out;
    }
};

class FakeLayout final : public ILayoutEditor {
public:
    std::set<std::string>                  not_editable;
    bool                                   refuse = false;
    std::map<std::string, RectPx>          applied;   // live overrides at the "host"
    std::vector<std::string>               reverted;
    int                                    apply_calls = 0;

    bool editable(const Boundary& b) const override { return not_editable.count(b.id) == 0; }
    std::optional<HostRect> apply(std::string_view id, RectPx rect) override {
        ++apply_calls;
        if (refuse) return std::nullopt;
        applied[std::string(id)] = rect;
        HostRect h;
        h.unit = "px";
        h.x = rect.x / 2.0;  // the app's own unit is half the viewport px
        h.y = rect.y / 2.0;
        h.w = rect.w / 2.0;
        h.h = rect.h / 2.0;
        return h;
    }
    void revert(std::string_view id) override {
        applied.erase(std::string(id));
        reverted.emplace_back(id);
    }
};

class FakeBoundaries final : public IBoundaryProvider {
public:
    std::vector<Boundary> result;
    std::vector<Boundary> hit(PointPx) const override { return result; }
};

class FakeJump final : public IJumpProvider {
public:
    std::vector<JumpTarget> list{{"title", "Title", "01JTITLE"}, {"stage2", "Stage 2", ""}};
    std::vector<std::string> jumped;
    std::vector<JumpTarget> targets() const override { return list; }
    bool jump(std::string_view id) override {
        jumped.emplace_back(id);
        return id != "missing";
    }
};

inline Boundary hp_bar() {
    Boundary b;
    b.kind  = "ui";
    b.id    = "hud/hp_bar";
    b.path  = "hud/hp_bar";
    b.label = "HP Bar";
    b.rect  = RectPx{23.0f, 9.0f, 461.0f, 32.0f};
    b.attrs_json = "{\"pfId\":\"el_01\"}";
    b.host_rect  = HostRect{"px", 23.0, 9.0, 461.0, 32.0};
    return b;
}

/// A fresh directory under the build tree for one test.
inline std::string fresh_dir(const std::string& name) {
    const std::string dir = std::string(ERGO_LIVE_REVIEW_TEST_TMP) + "/" + name;
    std::error_code ec;
    std::filesystem::remove_all(std::filesystem::path(dir), ec);
    ergo::io::ensure_directory(dir);
    return dir;
}

/// UUIDs 00000000-0000-4000-8000-00000000000N in order.
inline std::function<std::string()> counting_uuid() {
    auto n = std::make_shared<int>(0);
    return [n] {
        ++*n;
        return std::string("00000000-0000-4000-8000-00000000000") + std::to_string(*n);
    };
}

} // namespace lrtest
