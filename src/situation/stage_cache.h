#pragma once

// Internal: what a stage keeps between runs so the second run reads nothing.
//   SceneCache - parsed scene documents, by file (valid while size + mtime, or content hash, match)
//   AssetCache - loaded asset bytes, by abstract asset name, with a byte budget

#include "ergo/resource/loader.h"
#include "ergo/scene/scene.h"
#include "contained_files.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace ergo::situation::detail {

/// What one cache lookup cost.
struct ReadCost {
    bool        reused     = false;   // served without parsing / loading again
    std::size_t files_read = 0;
    std::size_t bytes_read = 0;
};

class SceneCache {
public:
    static constexpr std::size_t kMaxEntries = 64;

    /// A fresh copy of the scene document in `path`. Unchanged size + mtime: no read. Changed
    /// stamp but same content hash: read, no parse. Otherwise read and parse.
    std::unique_ptr<ergo::scene::Scene> get(const std::filesystem::path& path, std::size_t max_bytes,
                                            uint64_t& content_hash, ReadCost& cost, std::string& err);

private:
    struct Entry {
        FileStamp                           stamp;
        uint64_t                            hash = 0;
        std::unique_ptr<ergo::scene::Scene> scene;
        uint64_t                            last_use = 0;
    };
    std::map<std::string, Entry> entries_;
    uint64_t                     clock_ = 0;
};

class AssetCache {
public:
    /// Load (or reuse) the bytes of `asset` from `path`. The result stays valid until evict().
    const ergo::resource::LoadedResource* get(const std::string& asset, const std::filesystem::path& path,
                                              const std::vector<std::string>& tags, std::size_t max_bytes,
                                              ReadCost& cost, std::string& err);
    const ergo::resource::LoadedResource* find(const std::string& asset) const;

    /// A held asset is never evicted.
    void hold(const std::string& asset);
    void release(const std::string& asset);
    /// Drop least recently used, not held entries until the total is within `budget_bytes`.
    void evict(std::size_t budget_bytes);

    std::size_t total_bytes() const { return total_; }
    std::size_t size() const { return entries_.size(); }

private:
    struct Entry {
        std::string                    path;
        FileStamp                      stamp;
        ergo::resource::LoadedResource resource;
        uint64_t                       last_use = 0;
        bool                           held     = false;
    };
    std::map<std::string, Entry> entries_;
    std::size_t                  total_ = 0;
    uint64_t                     clock_ = 0;
};

} // namespace ergo::situation::detail
