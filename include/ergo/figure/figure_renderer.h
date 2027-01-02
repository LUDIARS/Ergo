#pragma once
/// ergo_figure — .ergofig を Vulkan で描く。
///
/// 自分の描き先 (4x MSAA、 色は画面の色のまま) に影の絵と体を描き、 まとめた絵を 1 枚の
/// 画像にする。 ホストの pass の形式に左右されないので、 どのゲームに載せても同じ絵になる。
/// ゲームの絵に重ねるところは `FigureLayer` が受け持つ。

#include "ergo/figure/figure_controls.h"
#include "ergo/figure/figure_file.h"
#include "ergo/figure/figure_frame.h"
#include "ergo/figure/figure_shaders.h"

#include <vulkan/vulkan.h>

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace ergo::figure {

/// 借りる Vulkan の物。 持ち主はホスト。
struct FigureDevice {
    VkPhysicalDevice physical = VK_NULL_HANDLE;
    VkDevice         device   = VK_NULL_HANDLE;
    VkQueue          queue    = VK_NULL_HANDLE;  ///< グラフィックスの列
    std::uint32_t    family   = 0;
    std::uint32_t    frames   = 3;               ///< 同時に GPU に積まれうるフレーム数より多く
};

struct FigureDrawOptions {
    bool  ground   = true;                 ///< 足元の影を描くか
    float clear[4] = {0, 0, 0, 0};         ///< 背景。 画面の色に透明度を掛けた値
};

class FigureRenderer {
public:
    FigureRenderer();
    ~FigureRenderer();
    FigureRenderer(const FigureRenderer&)            = delete;
    FigureRenderer& operator=(const FigureRenderer&) = delete;

    bool initialize(const FigureDevice& device, std::string& error);
    void shutdown();

    /// 新しいモデルを載せる。 失敗したら今の物をそのまま使い続ける。 GPU の手が空くのを待つ。
    /// `spirv` は `shader_requests(figure)` と同じ順。
    bool set_figure(std::shared_ptr<const Figure> figure, const std::vector<std::vector<std::uint32_t>>& spirv, std::string& error);
    const Figure* figure() const { return figure_.get(); }

    /// このモデルと、 影を描く自前の式を組み立てるための一覧。
    static std::vector<ShaderRequest> shader_requests(const Figure& figure);

    /// 描き先の大きさを変える。 同じなら何もしない。
    bool resize(std::uint32_t width, std::uint32_t height, std::string& error);

    /// pass の外で呼ぶ。 影と体を描き、 `color_view()` / `depth_view()` を読める状態にする。
    /// `weights` は、 名前で動かす所 (まばたき、 口の形など) の強さ。
    void record(VkCommandBuffer cmd, const FigurePose& pose, const FigureView& view, const FigureDrawOptions& options,
                const FigureWeights& weights = {});

    VkImageView   color_view() const;  ///< RGBA、 画面の色に透明度を掛けた値
    VkImage       color_image() const;
    VkImageView   depth_view() const;  ///< 4x MSAA の奥行き
    std::uint32_t width() const;
    std::uint32_t height() const;
    /// 描き先を作り直した回数。 descriptor を作り直す目印。
    std::uint32_t target_revision() const;

    struct Stats {
        std::uint32_t draws = 0, pipelines = 0, triangles = 0;
    };
    Stats stats() const;

private:
    struct Impl;
    std::unique_ptr<Impl>         impl_;
    std::shared_ptr<const Figure> figure_;
};

}  // namespace ergo::figure
