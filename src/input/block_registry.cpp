#include "ergo/input/block_registry.h"

#include <algorithm>

namespace ergo::input {

BlockRegistry::Id BlockRegistry::acquire(std::string_view reason) {
    std::lock_guard<std::mutex> lock(mutex_);
    Id id = nextId_++;
    if (nextId_ == 0) nextId_ = 1;  // wrap without ever issuing 0
    entries_.emplace_back(id, std::string(reason.substr(0, kMaxReasonBytes)));
    return id;
}

void BlockRegistry::release(Id id) {
    if (id == 0) return;
    std::lock_guard<std::mutex> lock(mutex_);
    entries_.erase(std::remove_if(entries_.begin(), entries_.end(),
                                  [id](const auto& e) { return e.first == id; }),
                   entries_.end());
}

std::size_t BlockRegistry::count() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return entries_.size();
}

std::vector<std::string> BlockRegistry::reasons() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<std::string> out;
    out.reserve(entries_.size());
    for (const auto& e : entries_) out.push_back(e.second);
    return out;
}

} // namespace ergo::input
