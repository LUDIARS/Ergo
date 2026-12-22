// ergo_tela_layer — the paths that need no GPU: without a Vulkan context the layer reports why and every
// frame call is a no-op (spec/module/tela_layer.md).
#include "ergo/tela_layer/tela_layer.h"

#include <gtest/gtest.h>

#include "ergo/render/frame_context.h"
#include "ergo/render/render_context.h"

#include <tela/runtime.hpp>

namespace {

using ergo::tela_layer::TelaLayer;

TEST(TelaLayer, WithoutVulkanItReportsWhyAndDrawsNothing) {
    ::tela::Runtime runtime;
    TelaLayer layer(runtime, "no-font.ttf", "no-shaders");
    ergo::render::RenderContext ctx;  // no VulkanContext
    layer.initialize(ctx);
    EXPECT_FALSE(layer.error().empty());
    layer.set_render_pass(VK_NULL_HANDLE);  // refused quietly: the error stays the first reason
    layer.request_prepare();
    layer.update(ergo::render::FrameContext{});
    EXPECT_FALSE(layer.changed());
    layer.record(VK_NULL_HANDLE, VkExtent2D{1, 1});
    layer.shutdown();
    layer.shutdown();  // twice is fine
}

TEST(TelaLayer, NothingChangesBeforeTheRendererStarts) {
    ::tela::Runtime runtime;
    TelaLayer layer(runtime, "", "");
    layer.set_prepare_each_frame(false);
    layer.update(ergo::render::FrameContext{});
    EXPECT_FALSE(layer.changed());
    EXPECT_TRUE(layer.error().empty());  // not initialised yet: no reason to report
    EXPECT_FALSE(layer.animating());
}

} // namespace
