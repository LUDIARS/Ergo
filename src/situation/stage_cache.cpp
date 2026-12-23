#include "stage_cache.h"

#include "json_util.h"

#include <utility>

namespace ergo::situation::detail {

std::unique_ptr<ergo::scene::Scene> SceneCache::get(const std::filesystem::path& path, std::size_t max_bytes,
                                                    uint64_t& content_hash, ReadCost& cost, std::string& err) {
    const std::string key = path.u8string();
    FileStamp         stamp;
    if (!stat_file(path, stamp)) {
        err = "the scene file does not exist";
        return nullptr;
    }
    auto found = entries_.find(key);
    if (found != entries_.end() && found->second.stamp == stamp) {
        found->second.last_use = ++clock_;
        cost.reused            = true;
        content_hash           = found->second.hash;
        return std::make_unique<ergo::scene::Scene>(*found->second.scene);
    }

    std::string text;
    if (!read_text_file(path, max_bytes, text, err)) return nullptr;
    cost.files_read += 1;
    cost.bytes_read += text.size();
    const uint64_t hash = fnv1a64(text);
    if (found != entries_.end() && found->second.hash == hash) {
        // Touched but not changed: keep the parsed document.
        found->second.stamp    = stamp;
        found->second.last_use = ++clock_;
        cost.reused            = true;
        content_hash           = hash;
        return std::make_unique<ergo::scene::Scene>(*found->second.scene);
    }

    std::unique_ptr<ergo::scene::Scene> scene = ergo::scene::Scene::load_json(text);
    if (!scene) {
        err = "the scene file is not a scene document";
        return nullptr;
    }
    if (scene->id().empty()) {
        err = "the scene document has no id";
        return nullptr;
    }
    if (found == entries_.end() && entries_.size() >= kMaxEntries) {
        auto oldest = entries_.begin();
        for (auto it = entries_.begin(); it != entries_.end(); ++it) {
            if (it->second.last_use < oldest->second.last_use) oldest = it;
        }
        entries_.erase(oldest);
    }
    Entry& entry   = entries_[key];
    entry.stamp    = stamp;
    entry.hash     = hash;
    entry.scene    = std::make_unique<ergo::scene::Scene>(*scene);
    entry.last_use = ++clock_;
    content_hash   = hash;
    return scene;
}

const ergo::resource::LoadedResource* AssetCache::get(const std::string& asset, const std::filesystem::path& path,
                                                      const std::vector<std::string>& tags, std::size_t max_bytes,
                                                      ReadCost& cost, std::string& err) {
    const std::string location = path.u8string();
    FileStamp         stamp;
    if (!stat_file(path, stamp)) {
        err = "the asset file does not exist";
        return nullptr;
    }
    if (stamp.size > max_bytes) {
        err = "the asset file is larger than " + std::to_string(max_bytes) + " bytes";
        return nullptr;
    }
    auto found = entries_.find(asset);
    if (found != entries_.end() && found->second.path == location && found->second.stamp == stamp) {
        found->second.last_use = ++clock_;
        cost.reused            = true;
        return &found->second.resource;
    }

    ergo::resource::Entry source;
    source.id   = asset;
    source.name = path.filename().u8string();
    source.path = location;
    source.tags = tags;
    ergo::resource::LoadedResource loaded;
    if (!ergo::resource::load(source, loaded)) {
        err = "the asset file cannot be read";
        return nullptr;
    }
    cost.files_read += 1;
    cost.bytes_read += loaded.bytes.size();

    const bool was_held = found != entries_.end() && found->second.held;
    if (found != entries_.end()) total_ -= found->second.resource.bytes.size();
    Entry& entry   = entries_[asset];
    entry.path     = location;
    entry.stamp    = stamp;
    entry.resource = std::move(loaded);
    entry.last_use = ++clock_;
    entry.held     = was_held;
    total_ += entry.resource.bytes.size();
    return &entry.resource;
}

const ergo::resource::LoadedResource* AssetCache::find(const std::string& asset) const {
    const auto found = entries_.find(asset);
    return found == entries_.end() ? nullptr : &found->second.resource;
}

void AssetCache::hold(const std::string& asset) {
    const auto found = entries_.find(asset);
    if (found != entries_.end()) found->second.held = true;
}

void AssetCache::release(const std::string& asset) {
    const auto found = entries_.find(asset);
    if (found != entries_.end()) found->second.held = false;
}

void AssetCache::evict(std::size_t budget_bytes) {
    while (total_ > budget_bytes) {
        auto victim = entries_.end();
        for (auto it = entries_.begin(); it != entries_.end(); ++it) {
            if (it->second.held) continue;
            if (victim == entries_.end() || it->second.last_use < victim->second.last_use) victim = it;
        }
        if (victim == entries_.end()) return;   // everything left is held by the current recipe
        total_ -= victim->second.resource.bytes.size();
        entries_.erase(victim);
    }
}

} // namespace ergo::situation::detail
