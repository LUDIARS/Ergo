#pragma once
/// ergo_figure — .ergofig を、 動いているゲームの画面に出すレイヤー。
///
///   ergo::figure::FigureLayer figure;
///   figure.watch("exports", "hero");                 // フォルダを見張る
///   composer.add_pass(pass, {&stage, &figure});
///   composer.set_pre_pass_hook(0, &FigureLayer::prepare_hook, &figure);
///   ...
///   figure.play("walk");
///
/// ファイルが変わると、 式の組み立てまでを別のスレッドで済ませてから入れ替える。 読めない
/// ファイルのときは今の見た目のまま続け、 理由を `on_message` と `message()` で知らせる。

#include "ergo/figure/figure_file.h"
#include "ergo/figure/figure_renderer.h"
#include "ergo/figure/figure_shaders.h"
#include "ergo/figure/figure_watch.h"
#include "ergo/render/render_layer.h"

#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <string>

namespace ergo::figure {

struct FigureLayerConfig {
    std::string shader_cache;       ///< 組み立てた式を残すフォルダ (空 = 残さない)
    std::string glslc;              ///< 空なら探す
    bool        host_depth = false; ///< 所属 pass に奥行きがある: 背景の物との前後を合わせる
    VkSampleCountFlagBits host_samples = VK_SAMPLE_COUNT_1_BIT;
    float       watch_seconds = 0.4f;
};

class FigureLayer final : public render::IRenderLayer {
public:
    explicit FigureLayer(FigureLayerConfig config = {});
    ~FigureLayer() override;

    /// 見張る所 (ファイルかフォルダ) を決める。
    void watch(const std::string& path, const std::string& prefix = {});
    /// 1 つのファイルを、 読み終わるまで待って入れる。 initialize の後に呼ぶ。
    bool load_now(const std::string& path);

    /// 動きを替える。 空か、 知らない名前なら、 書き出した時の姿勢。
    void play(const std::string& clip);
    void set_speed(float speed) { speed_ = speed; }
    void seek(float seconds) { time_ = seconds; }
    void set_placement(const Mat4& m) { view_.placement = m; }
    /// ゲームの光の来る向き (ワールド)。 nullopt でファイルの設定に戻す。
    void set_light(std::optional<Vec3> towards_light) { view_.light = towards_light; }
    void set_pixel_scale(float scale) { view_.pixel_scale = scale; }
    /// 名前で動かす所の強さ (`control_names(*figure())` の名前)。 モデルを入れ替えても残る。 無い名前は何も起こさない。
    void set_control(const std::string& name, float weight) { weights_[name] = weight; }
    FigureDrawOptions& options() { return options_; }

    const Figure*      figure() const { return renderer_.figure(); }
    const std::string& message() const { return message_; }
    bool               failed() const { return failed_; }
    std::uint32_t      revision() const { return revision_; }  ///< 入れ替えた回数
    std::function<void(const std::string& message, bool error)> on_message;
    FigureRenderer&    renderer() { return renderer_; }

    /// FrameComposer::set_pre_pass_hook に渡す物 (user = このレイヤー)。
    static void prepare_hook(VkCommandBuffer cmd, std::uint32_t image_index, const render::FrameContext& frame, void* user);

    void initialize(render::RenderContext& ctx) override;
    void set_render_pass(VkRenderPass pass) override;
    void update(const render::FrameContext& frame) override;
    void record(VkCommandBuffer cmd, VkExtent2D extent) override;
    void shutdown() override;

private:
    struct Loaded {
        std::string                             path, error;
        std::shared_ptr<Figure>                 figure;
        std::vector<std::vector<std::uint32_t>> spirv;
    };
    Loaded read(const std::string& path);
    bool   take(Loaded&& loaded);
    void   say(const std::string& message, bool error);
    void   prepare(VkCommandBuffer cmd, const render::FrameContext& frame);
    bool   make_overlay(VkRenderPass pass);
    void   point_overlay();

    FigureLayerConfig   config_;
    FigureShaders       shaders_;
    FigureRenderer      renderer_;
    FigureWatch         watch_;
    std::future<Loaded> loading_;
    FigureView          view_;
    FigurePose          pose_;
    FigureDrawOptions   options_;
    FigureWeights       weights_;
    std::string         clip_, message_;
    float               speed_ = 1, time_ = 0;
    double              next_look_ = 0;
    bool                failed_ = false, ready_ = false;
    std::uint32_t       revision_ = 0;

    FigureDevice          device_;
    bool                  linear_target_ = false;
    VkDescriptorSetLayout set_layout_ = VK_NULL_HANDLE;
    VkPipelineLayout      layout_     = VK_NULL_HANDLE;
    VkPipeline            pipeline_   = VK_NULL_HANDLE;
    VkDescriptorPool      pool_       = VK_NULL_HANDLE;
    VkDescriptorSet       set_        = VK_NULL_HANDLE;
    VkSampler             sampler_    = VK_NULL_HANDLE;
    std::uint32_t         pointed_    = 0;
};

}  // namespace ergo::figure
