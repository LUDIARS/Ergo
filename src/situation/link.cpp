#include "ergo/situation/link.h"

#include "ergo/common/ws_client.h"
#include "ergo/situation/load.h"
#include "json_util.h"
#include "link_frames.h"

#include <chrono>
#include <cmath>
#include <deque>
#include <mutex>
#include <utility>
#include <vector>

namespace ergo::situation {

namespace {

namespace jsonm = ::ergo::common::jsonm;
namespace ws    = ::ergo::common::ws;
using Clock     = std::chrono::steady_clock;

struct Request {
    std::string      type;
    double           seq = 0.0;
    jsonm::JsonValue body;
};

bool known_type(const std::string& type) {
    static const char* const kTypes[] = {"pin", "unpin", "preview", "preview_clear", "fact_override", "fact_clear",
                                         "stage", "stage_clear", "capture_stage", "reload"};
    for (const char* known : kTypes) {
        if (type == known) return true;
    }
    return false;
}

double seq_of(const jsonm::JsonValue& msg) {
    const jsonm::JsonValue* seq = msg.find("seq");
    return (seq && seq->is_number() && std::isfinite(seq->n)) ? seq->n : 0.0;
}

} // namespace

struct Link::Impl {
    // Guards app / hook / caps / set_hash / queue / resend_state, and serializes outgoing frames.
    mutable std::mutex       mtx;
    std::string              app = "anonymous";
    SendHook                 hook;
    std::vector<std::string> caps;
    std::string              set_hash;
    std::deque<Request>      queue;
    bool                     resend_state = true;

    // Host thread only.
    Runtime*          runtime  = nullptr;
    Facts*            facts    = nullptr;
    StageDirector*    director = nullptr;
    ReloadFn          reload;
    std::string       last_state;
    Clock::time_point last_state_time{};
    uint64_t          report_serial = 0;
    bool              started       = false;

    ws::Client client;   // last: destroyed (and stopped) first

    void send_locked(const std::string& frame) {
        if (hook) hook(frame);
        else client.send_text(frame);
    }

    void send(const std::string& frame) {
        std::lock_guard<std::mutex> lk(mtx);
        send_locked(frame);
    }

    // Connection (re)opened: worker thread, or set_transport().
    void announce() {
        std::lock_guard<std::mutex> lk(mtx);
        send_locked(detail::hello_frame(app, caps, set_hash));
        resend_state = true;
    }

    /// Host thread: what `hello` says about this game, taken from the attached objects.
    void refresh_hello() {
        std::vector<std::string> next;
        if (dev_build() && runtime) {
            next.emplace_back("pin");
            next.emplace_back("preview");
            if (director) {
                next.emplace_back("stage");
                next.emplace_back("capture");
                if (director->supports_goto()) next.emplace_back("goto");
            }
        }
        if (reload) next.emplace_back("reload");
        std::string hash;
        if (runtime && runtime->set()) hash = ergo::situation::set_hash(*runtime->set(), runtime->lock());
        std::lock_guard<std::mutex> lk(mtx);
        caps     = std::move(next);
        set_hash = std::move(hash);
    }

    // Worker thread (or the caller of receive()).
    bool on_text(const std::string& text) {
        if (text.size() > Link::kMaxFrameBytes) {
            send(detail::ack_frame(0.0, false, "the frame is larger than 1 MiB"));
            return false;
        }
        jsonm::JsonValue msg;
        if (!jsonm::parse(text, msg, detail::small_document_limits(Link::kMaxFrameBytes)) || !msg.is_object()) {
            send(detail::ack_frame(0.0, false, "the frame is not a JSON object"));
            return false;
        }
        Request request;
        request.type = detail::string_member(msg, "type");
        request.seq  = seq_of(msg);
        if (!known_type(request.type)) {
            send(detail::ack_frame(request.seq, false, "unknown type '" + request.type + "'"));
            return false;
        }
        request.body = std::move(msg);
        std::lock_guard<std::mutex> lk(mtx);
        if (queue.size() >= Link::kMaxQueued) {
            send_locked(detail::ack_frame(request.seq, false, "too many requests are waiting"));
            return false;
        }
        queue.push_back(std::move(request));
        return true;
    }

    bool apply_values(const jsonm::JsonValue* values, bool as_fact, std::string& err) {
        if (!values || !values->is_object() || !values->o) {
            err = as_fact ? "facts must be an object" : "values must be an object";
            return false;
        }
        bool all = true;
        for (const auto& [name, item] : *values->o) {
            Value value;
            bool ok = detail::value_from_json(item, value);
            if (ok) {
                ok = as_fact ? facts->set_override(name, value) : runtime->preview(name, value);
            }
            if (!ok) {
                all = false;
                err += (err.empty() ? "refused: " : ", ") + name;
            }
        }
        return all;
    }

    bool clear_facts(const jsonm::JsonValue* names, std::string& err) {
        if (!names || (names->is_array() && names->a && names->a->empty())) {
            facts->clear_overrides();
            return true;
        }
        if (!names->is_array() || !names->a) {
            err = "facts must be a list of names";
            return false;
        }
        for (const jsonm::JsonValue& name : *names->a) {
            if (name.is_string()) facts->clear_override(name.s);
        }
        return true;
    }

    bool stage(const jsonm::JsonValue* body, std::string& err) {
        if (!director) {
            err = "this game has no stage director";
            return false;
        }
        if (!body || !body->is_object()) {
            err = "recipe must be an object";
            return false;
        }
        StageRecipe recipe;
        return parse_stage_recipe(jsonm::serialize(*body), recipe, err) && director->request(recipe, err);
    }

    /// One request on the host thread. Frames to send after the ack go to `after`.
    bool apply_one(const Request& request, std::string& err, std::vector<std::string>& after) {
        if (!runtime || !facts) {
            err = "no runtime is attached";
            return false;
        }
        const jsonm::JsonValue& msg = request.body;
        if (request.type == "reload") {
            if (!reload) {
                err = "this game cannot reload";
                return false;
            }
            const bool ok = reload(err);
            refresh_hello();
            {
                std::lock_guard<std::mutex> lk(mtx);
                after.push_back(detail::hello_frame(app, caps, set_hash));
            }
            return ok;
        }
        if (!dev_build()) {
            err = "not available in this build";
            return false;
        }
        if (request.type == "pin") {
            if (runtime->pin(detail::string_member(msg, "layer"), detail::string_member(msg, "id"))) return true;
            err = "unknown layer or situation";
            return false;
        }
        if (request.type == "unpin") {
            const std::string layer = detail::string_member(msg, "layer");
            if (layer.empty()) runtime->unpin_all();
            else runtime->unpin(layer);
            return true;
        }
        if (request.type == "preview") return apply_values(msg.find("values"), false, err);
        if (request.type == "preview_clear") {
            runtime->preview_clear();
            return true;
        }
        if (request.type == "fact_override") return apply_values(msg.find("facts"), true, err);
        if (request.type == "fact_clear") return clear_facts(msg.find("facts"), err);
        if (request.type == "stage") return stage(msg.find("recipe"), err);
        if (!director) {
            err = "this game has no stage director";
            return false;
        }
        if (request.type == "stage_clear") {
            director->request_clear();
            return true;
        }
        // capture_stage
        const std::string id = detail::string_member(msg, "id");
        if (!is_valid_recipe_id(id)) {
            err = "id must be <id> or <id>/<id>";
            return false;
        }
        after.push_back(detail::stage_captured_frame(
            request.seq, director->capture(id, detail::string_member(msg, "situation"))));
        return true;
    }

    std::size_t poll() {
        std::deque<Request> requests;
        bool                resend = false;
        {
            std::lock_guard<std::mutex> lk(mtx);
            requests.swap(queue);
            resend       = resend_state;
            resend_state = false;
        }
        std::size_t applied = 0;
        for (const Request& request : requests) {
            std::string              err;
            std::vector<std::string> after;
            const bool               ok = apply_one(request, err, after);
            if (ok) ++applied;
            std::lock_guard<std::mutex> lk(mtx);
            send_locked(detail::ack_frame(request.seq, ok, ok ? std::string() : err));
            for (const std::string& frame : after) send_locked(frame);
        }
        if (director && director->report_serial() != report_serial) {
            report_serial = director->report_serial();
            send(detail::stage_report_frame(director->last_report(), director->phase()));
        }
        if (runtime && facts) {
            std::string frame = detail::state_frame(*runtime, *facts, director, Link::kMaxStateBytes);
            const Clock::time_point now = Clock::now();
            const double since = std::chrono::duration<double, std::milli>(now - last_state_time).count();
            if (resend || frame != last_state || since >= Link::kStateIntervalMs) {
                send(frame);
                last_state      = std::move(frame);
                last_state_time = now;
            }
        }
        return applied;
    }
};

Link::Link() : impl_(std::make_unique<Impl>()) {
    Impl* impl = impl_.get();
    impl_->client.set_on_open([impl] { impl->announce(); });
    impl_->client.set_on_text([impl](const std::string& text) { impl->on_text(text); });
}

Link::~Link() { disconnect(); }

bool Link::connect(const std::string& host, uint16_t port, const std::string& path) {
    if (impl_->started || host.empty() || port == 0) return false;
    {
        std::lock_guard<std::mutex> lk(impl_->mtx);
        if (impl_->hook) return false;
    }
    impl_->started = true;
    impl_->client.start(host, port, path.empty() ? std::string("/situation/ws") : path);
    return true;
}

void Link::disconnect() {
    if (!impl_->started) return;
    impl_->client.stop();
    impl_->started = false;
}

bool Link::is_connected() const {
    {
        std::lock_guard<std::mutex> lk(impl_->mtx);
        if (impl_->hook) return true;
    }
    return impl_->client.is_connected();
}

void Link::set_app_name(std::string app) {
    std::lock_guard<std::mutex> lk(impl_->mtx);
    impl_->app = std::move(app);
}

void Link::attach(Runtime* runtime, Facts* facts, StageDirector* director) {
    impl_->runtime       = runtime;
    impl_->facts         = facts;
    impl_->director      = director;
    impl_->report_serial = director ? director->report_serial() : 0;
    impl_->last_state.clear();
    impl_->refresh_hello();
    // A peer that already got a `hello` learns the new capabilities.
    if (is_connected()) impl_->announce();
}

void Link::set_reload(ReloadFn fn) {
    impl_->reload = std::move(fn);
    impl_->refresh_hello();
    if (is_connected()) impl_->announce();
}

std::size_t Link::poll() { return impl_->poll(); }

void Link::set_transport(SendHook hook) {
    // The hook replaces the socket; never feed both.
    if (hook) disconnect();
    {
        std::lock_guard<std::mutex> lk(impl_->mtx);
        impl_->hook = std::move(hook);
        if (!impl_->hook) return;
    }
    impl_->announce();
}

bool Link::receive(const std::string& frame) { return impl_->on_text(frame); }

} // namespace ergo::situation
