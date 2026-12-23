#pragma once

/// AssetLock - the table from an abstract asset ("asset:harbor-night/ambience") to the real thing
/// (`assets.lock.json`, schema ergo-situation-assets-lock-v1).

#include "ergo/situation/finding.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace ergo::situation {

constexpr std::size_t kMaxLockEntries = 4096;

enum class LockState : uint8_t { Resolved, Ambiguous, Missing };

struct LockEntry {
    std::string              asset;
    std::string              kind;
    LockState                state = LockState::Missing;
    std::string              file;   // relative to the asset root, or ""
    std::string              name;   // a real thing that is not a file (a music state name ...), or ""
    std::vector<std::string> tags;
    std::string              by;     // auto / human / ai
};

struct AssetLock {
    std::vector<LockEntry> entries;

    const LockEntry* find(const std::string& asset) const;
};

/// Read the table. Entries that cannot be read are skipped with a SIT-C09 finding. A `file` that
/// leaves the asset root is kept (so a tool can show and fix it); check_set() reports it (SIT-C08).
bool parse_lock(std::string_view json, AssetLock& out, std::vector<Finding>& findings);
std::string to_json(const AssetLock& lock);

const char* to_string(LockState state);

} // namespace ergo::situation
