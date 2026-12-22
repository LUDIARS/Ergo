#include "ergo/input/block_token.h"

#include <utility>

namespace ergo::input {

BlockToken::BlockToken(std::weak_ptr<BlockRegistry> registry, BlockRegistry::Id id) noexcept
    : registry_(std::move(registry)), id_(id) {}

BlockToken::~BlockToken() { release(); }

BlockToken::BlockToken(BlockToken&& other) noexcept
    : registry_(std::move(other.registry_)), id_(std::exchange(other.id_, 0)) {}

BlockToken& BlockToken::operator=(BlockToken&& other) noexcept {
    if (this != &other) {
        release();
        registry_ = std::move(other.registry_);
        id_ = std::exchange(other.id_, 0);
    }
    return *this;
}

void BlockToken::release() noexcept {
    if (id_ == 0) return;
    if (auto registry = registry_.lock()) {
        try {
            registry->release(id_);
        } catch (...) {
            // Locking can throw only on a broken mutex; dropping the request is all we can do.
        }
    }
    registry_.reset();
    id_ = 0;
}

} // namespace ergo::input
