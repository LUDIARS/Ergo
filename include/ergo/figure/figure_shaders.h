#pragma once
/// ergo_figure — 塗りの式 (GLSL) を SPIR-V にする。
///
/// Vulkan SDK の `glslc` を呼び、 結果を中身のハッシュの名前で残す。 2 回目からは
/// 残した物を読むだけで、 glslc が無くても動く (配布するときは残した物を一緒に入れる)。
/// 値だけを変えた書き出しでは式が同じなので、 組み立て直しは起きない。

#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace ergo::figure {

enum class ShaderStage : std::uint8_t { Vertex, Fragment };

struct ShaderRequest {
    ShaderStage stage = ShaderStage::Vertex;
    std::string source;
};

class FigureShaders {
public:
    /// `cache_dir` に SPIR-V を残す (空 = 残さない)。 `glslc` が空なら、 環境変数 ERGO_GLSLC、
    /// VULKAN_SDK、 PATH の順に探す。
    explicit FigureShaders(std::string cache_dir = {}, std::string glslc = {});

    /// まとめて組み立てる。 1 つでも失敗したら false と、 最初の理由。 別のスレッドから呼んでよい。
    bool compile(const std::vector<ShaderRequest>& requests, std::vector<std::vector<std::uint32_t>>& out, std::string& error);

    /// 中身から決まる名前。
    static std::string key(const ShaderRequest& request);
    const std::string& glslc() const { return glslc_; }
    /// これまでに glslc を呼んだ回数。
    std::uint32_t compiled() const { return compiled_; }

private:
    bool one(const ShaderRequest& request, std::vector<std::uint32_t>& out, std::string& error);

    std::string cache_dir_, glslc_;
    std::mutex  mutex_;
    std::unordered_map<std::string, std::vector<std::uint32_t>> ready_;
    std::uint32_t compiled_ = 0;
};

}  // namespace ergo::figure
