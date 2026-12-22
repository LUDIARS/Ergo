#pragma once
/// Capture requests handed from IFrameCapture::request (any thread) to the render thread, in the shape of
/// ergo::render::ScreenshotBridge (request → consume_request → publish / publish_failure), but asynchronous:
/// the waiting side gets a callback instead of blocking (§5.2). Private to ergo_live_review_overlay.

#include <cstddef>
#include <functional>
#include <mutex>
#include <optional>
#include <vector>

#include "ergo/live_review/types.h"

namespace ergo::live_review::detail {

class CaptureQueue {
public:
    using Done = std::function<void(std::optional<Image>)>;

    /// [any thread] Queues `done`; it is called once with the next captured frame or std::nullopt.
    void request(Done done);

    /// [render thread] True when requests wait and no capture is in flight: they become the in-flight ones
    /// and the caller records the read of this frame.
    bool consume_request();

    /// [render thread] The in-flight capture finished: every in-flight callback gets a copy of `image`.
    void publish(const Image& image);
    /// [render thread] The in-flight capture failed (or none could be recorded): callbacks get std::nullopt.
    void publish_failure();
    /// [render thread] Fails every request, waiting or in flight (shutdown).
    void fail_all();

    bool        in_flight() const;
    std::size_t waiting() const;

private:
    std::vector<Done> take_in_flight();

    mutable std::mutex mu_;
    std::vector<Done>  waiting_;
    std::vector<Done>  in_flight_;
};

} // namespace ergo::live_review::detail
