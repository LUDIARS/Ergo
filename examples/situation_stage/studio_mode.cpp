#include "studio_mode.h"

#include <cstdio>

#if defined(SITUATION_EXAMPLE_HAS_LINK)
#include "ergo/situation/link.h"

#include <atomic>
#include <chrono>
#include <csignal>
#include <thread>
#endif

namespace harbor_example {

bool parse_endpoint(const std::string& text, std::string& host, uint16_t& port) {
    const std::size_t colon = text.rfind(':');
    if (colon == std::string::npos || colon == 0 || colon > 255 || colon + 1 >= text.size()) return false;
    const std::string digits = text.substr(colon + 1);
    if (digits.size() > 5) return false;
    unsigned value = 0;
    for (const char c : digits) {
        if (c < '0' || c > '9') return false;
        value = value * 10 + static_cast<unsigned>(c - '0');
    }
    if (value == 0 || value > 65535) return false;
    host = text.substr(0, colon);
    port = static_cast<uint16_t>(value);
    return true;
}

#if defined(SITUATION_EXAMPLE_HAS_LINK)

namespace {

std::atomic<bool> g_stop{false};

void on_interrupt(int) { g_stop.store(true); }

} // namespace

int run_studio(Session& session, const std::string& host, uint16_t port, double seconds) {
    namespace sit = ergo::situation;
    using Clock   = std::chrono::steady_clock;

    sit::Link link;
    link.set_app_name("harbor-example");
    link.attach(session.runtime.get(), &session.facts, session.director.get());
    link.set_reload([&session](std::string& err) { return session.reload(err); });
    if (!link.connect(host, port)) {
        std::fprintf(stderr, "could not start connecting to %s:%u\n", host.c_str(), static_cast<unsigned>(port));
        return 1;
    }
    std::printf("connecting to ws://%s:%u/situation/ws (Ctrl+C to stop)\n", host.c_str(),
                static_cast<unsigned>(port));
    std::signal(SIGINT, on_interrupt);

    const auto              frame     = std::chrono::microseconds(16667);
    const Clock::time_point start     = Clock::now();
    Clock::time_point       next      = start;
    bool                    connected = false;
    while (!g_stop.load()) {
        if (seconds > 0.0 && std::chrono::duration<double>(Clock::now() - start).count() >= seconds) break;
        if (link.is_connected() != connected) {
            connected = !connected;
            std::printf("%s\n", connected ? "connected" : "disconnected (retrying)");
        }
        // Requests from the tool are applied here, between two ticks.
        link.poll();
        session.tick(1000.0 / 60.0);
        for (const sit::Event& e : session.runtime->drain_events()) {
            std::printf("%s %s/%s\n", sit::to_string(e.kind), e.layer.c_str(), e.id.c_str());
        }
        next += frame;
        std::this_thread::sleep_until(next);
    }
    link.disconnect();
    return 0;
}

#else

int run_studio(Session&, const std::string&, uint16_t, double) {
    std::fprintf(stderr, "this build has no ergo_situation_link (ERGO_BUILD_SITUATION_LINK=OFF)\n");
    return 2;
}

#endif

} // namespace harbor_example
