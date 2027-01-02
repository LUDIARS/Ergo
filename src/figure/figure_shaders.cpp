#include "ergo/figure/figure_shaders.h"

#include "ergo/common/env_var.h"
#include "ergo/io/file.h"
#include "figure_process.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <system_error>
#include <thread>

namespace ergo::figure {
namespace {

namespace fs = std::filesystem;

constexpr char          kRecipe[]  = "figure-1 -O --target-env=vulkan1.1";  // 変えると、 残した物は使われなくなる
constexpr std::uint32_t kSpirvMagic = 0x07230203;

std::string find_glslc() {
    if (const std::string v = common::env_var("ERGO_GLSLC"); !v.empty()) return v;
#if defined(_WIN32)
    constexpr const char* kName = "glslc.exe";
#else
    constexpr const char* kName = "glslc";
#endif
    if (const std::string sdk = common::env_var("VULKAN_SDK"); !sdk.empty())
        for (const char* dir : {"Bin", "bin"}) {
            std::error_code ec;
            const fs::path p = fs::u8path(sdk) / dir / kName;
            if (fs::exists(p, ec)) return p.u8string();
        }
    return kName;  // PATH から
}

std::uint64_t fnv(std::uint64_t h, const std::string& s) {
    for (const unsigned char c : s) h = (h ^ c) * 1099511628211ull;
    return h;
}

bool to_words(const std::vector<std::uint8_t>& b, std::vector<std::uint32_t>& out) {
    if (b.size() < 20 || b.size() % 4) return false;
    std::vector<std::uint32_t> w(b.size() / 4);
    std::memcpy(w.data(), b.data(), b.size());
    if (w[0] != kSpirvMagic) return false;
    out = std::move(w);
    return true;
}

}  // namespace

FigureShaders::FigureShaders(std::string cache_dir, std::string glslc)
    : cache_dir_(std::move(cache_dir)), glslc_(glslc.empty() ? find_glslc() : std::move(glslc)) {}

std::string FigureShaders::key(const ShaderRequest& r) {
    const std::string stage = r.stage == ShaderStage::Vertex ? "vert" : "frag";
    const std::uint64_t a = fnv(fnv(fnv(14695981039346656037ull, kRecipe), stage), r.source);
    const std::uint64_t b = fnv(fnv(a ^ 0x9e3779b97f4a7c15ull, r.source), std::to_string(r.source.size()));
    char name[48];
    std::snprintf(name, sizeof(name), "%016llx%016llx.%s", static_cast<unsigned long long>(a), static_cast<unsigned long long>(b), stage.c_str());
    return name;
}

bool FigureShaders::one(const ShaderRequest& r, std::vector<std::uint32_t>& out, std::string& error) {
    const std::string name = key(r);
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        if (const auto it = ready_.find(name); it != ready_.end()) { out = it->second; return true; }
    }
    std::error_code ec;
    const fs::path  kept = cache_dir_.empty() ? fs::path() : fs::u8path(cache_dir_) / (name + ".spv");
    std::vector<std::uint8_t> bytes;
    if (!kept.empty() && fs::exists(kept, ec) && io::read_file_bytes(kept.u8string(), bytes) && to_words(bytes, out)) {
        const std::lock_guard<std::mutex> lock(mutex_);
        ready_[name] = out;
        return true;
    }

    // 作業用の名前は、 同時に動く別の実行とも重ならないようにする
    static std::atomic<std::uint32_t> serial{0};
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const fs::path base = (cache_dir_.empty() ? fs::temp_directory_path(ec) : fs::u8path(cache_dir_)) /
                          ("work-" + std::to_string(stamp) + "-" + std::to_string(serial++));
    if (!cache_dir_.empty()) fs::create_directories(fs::u8path(cache_dir_), ec);
    const std::string src = base.u8string() + (r.stage == ShaderStage::Vertex ? ".vert" : ".frag");
    const std::string spv = base.u8string() + ".spv", log = base.u8string() + ".log";
    bool ok = false;
    if (!io::write_file(src, r.source)) {
        error = "式を書き出せない: " + src;
    } else {
        const int code = detail::run_process(glslc_, {"-O", "--target-env=vulkan1.1", src, "-o", spv}, log);
        if (code < 0) {
            error = "glslc を起動できない (" + glslc_ + ")。 Vulkan SDK を入れるか、 ERGO_GLSLC で場所を渡す";
        } else if (code != 0) {
            std::string text;
            io::read_file(log, text);
            error = "式を組み立てられない: " + text.substr(0, 1000);
        } else if (!io::read_file_bytes(spv, bytes) || !to_words(bytes, out)) {
            error = "glslc の答えが読めない";
        } else {
            ok = true;
        }
    }
    for (const auto& f : {src, log}) fs::remove(fs::u8path(f), ec);
    if (ok && !kept.empty()) fs::rename(fs::u8path(spv), kept, ec);
    if (!ok || kept.empty() || ec) fs::remove(fs::u8path(spv), ec);
    if (!ok) return false;
    const std::lock_guard<std::mutex> lock(mutex_);
    ready_[name] = out;
    ++compiled_;
    return true;
}

bool FigureShaders::compile(const std::vector<ShaderRequest>& requests, std::vector<std::vector<std::uint32_t>>& out, std::string& error) {
    out.assign(requests.size(), {});
    std::vector<std::string> errors(requests.size());
    std::atomic<std::size_t> next{0};
    std::atomic<bool>        good{true};
    const auto work = [&] {
        for (std::size_t i; (i = next++) < requests.size() && good;)
            if (!one(requests[i], out[i], errors[i])) good = false;
    };
    const std::size_t n = std::min<std::size_t>(requests.size(), std::max(1u, std::thread::hardware_concurrency()));
    std::vector<std::thread> pool;
    for (std::size_t i = 1; i < n; ++i) pool.emplace_back(work);
    work();
    for (auto& t : pool) t.join();
    if (good) return true;
    for (const auto& e : errors)
        if (!e.empty()) { error = e; break; }
    return false;
}

}  // namespace ergo::figure
