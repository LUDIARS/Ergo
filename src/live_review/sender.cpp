#include "sender.h"

#include "ergo/common/json_min.h"

namespace ergo::live_review::detail {

std::string task_id_from_response(const std::string& body) {
    if (body.empty() || body.size() > kResponseLimitBytes) return {};
    common::jsonm::ParseLimits limits;
    limits.max_input_bytes = kResponseLimitBytes;
    limits.max_values      = 4096;
    limits.max_depth       = 16;
    common::jsonm::JsonValue value;
    if (!common::jsonm::parse(body, value, limits) || !value.is_object()) return {};
    const common::jsonm::JsonValue* id = value.find("id");
    if (id == nullptr || !id->is_string() || id->s.size() > 128) return {};
    return id->s;
}

Sender::Sender(std::string outbox_dir, ITransport* transport, std::shared_ptr<ITaskRunner> runner)
    : outbox_(std::move(outbox_dir)),
      transport_(transport),
      runner_(std::move(runner)),
      box_(std::make_shared<ResultBox>()) {}

void Sender::tick(double now, const std::string& url, const std::string& token) {
    std::vector<Result> results;
    {
        std::lock_guard<std::mutex> lock(box_->mutex);
        results.swap(box_->results);
    }
    for (Result& r : results) {
        if (r.response.body.size() > kResponseLimitBytes) r.response.body.resize(kResponseLimitBytes);
        if (outbox_.on_response(r.id, r.response, now) == SendOutcome::Delivered) {
            last_task_id_ = task_id_from_response(r.response.body);
        }
    }

    if (transport_ == nullptr || url.empty()) return;
    for (const std::string& id : outbox_.take_due(now)) {
        const OutboxEntry* entry = outbox_.find(id);
        if (entry == nullptr) continue;
        if (!runner_) runner_ = make_thread_runner();
        TransportRequest request{url, entry->body, token};
        std::weak_ptr<ResultBox> box = box_;
        ITransport* transport = transport_;
        runner_->post([box, transport, request = std::move(request), id]() {
            TransportResponse response = transport->post(request);
            if (auto target = box.lock()) {
                std::lock_guard<std::mutex> lock(target->mutex);
                target->results.push_back(Result{id, std::move(response)});
            }
        });
    }
}

} // namespace ergo::live_review::detail
