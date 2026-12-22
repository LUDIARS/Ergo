#pragma once

#include "ergo/input/block_registry.h"
#include <memory>

namespace ergo::input {

/// One live block request (move-only). Destroying or release()-ing it removes
/// the request. A default-constructed token holds nothing (the disabled build
/// hands these out). Safe to outlive the InputSystem that issued it.
class BlockToken {
public:
    BlockToken() noexcept = default;
    BlockToken(std::weak_ptr<BlockRegistry> registry, BlockRegistry::Id id) noexcept;
    ~BlockToken();

    BlockToken(BlockToken&& other) noexcept;
    BlockToken& operator=(BlockToken&& other) noexcept;
    BlockToken(const BlockToken&) = delete;
    BlockToken& operator=(const BlockToken&) = delete;

    /// Removes the request now. Idempotent.
    void release() noexcept;

    /// True while this token holds a request.
    bool valid() const noexcept { return id_ != 0; }

private:
    std::weak_ptr<BlockRegistry> registry_;
    BlockRegistry::Id id_ = 0;
};

} // namespace ergo::input
