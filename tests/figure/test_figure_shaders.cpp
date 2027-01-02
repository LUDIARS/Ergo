#include "gtest/gtest.h"

#include "ergo/figure/figure_shaders.h"
#include "synthetic_figure.h"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;
using namespace ergo::figure;

namespace {

fs::path folder(const char* tag) {
    return fs::temp_directory_path() / ("ergo_figure_spv_" + std::string(tag) + "_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
}

}  // namespace

TEST(FigureShaders, KeptCodeNeedsNoCompiler) {
    const fs::path d = folder("kept");
    fs::create_directories(d);
    const ShaderRequest r{ShaderStage::Fragment, "anything"};
    const std::uint32_t code[6] = {0x07230203, 0x10300, 0, 8, 0, 0};
    std::ofstream(d / (FigureShaders::key(r) + ".spv"), std::ios::binary).write(reinterpret_cast<const char*>(code), sizeof(code));
    FigureShaders s(d.u8string(), "/no/such/glslc");
    std::vector<std::vector<std::uint32_t>> out;
    std::string error;
    ASSERT_TRUE(s.compile({r}, out, error));
    EXPECT_EQ(out[0].size(), 6u);
    EXPECT_EQ(s.compiled(), 0u);
    std::error_code ec;
    fs::remove_all(d, ec);
}

TEST(FigureShaders, MissingCompilerSaysWhatToDo) {
    FigureShaders s("", "/no/such/glslc");
    std::vector<std::vector<std::uint32_t>> out;
    std::string error;
    EXPECT_FALSE(s.compile({{ShaderStage::Vertex, figure_test::kVertex}}, out, error));
    EXPECT_NE(error.find("ERGO_GLSLC"), std::string::npos);
}

TEST(FigureShaders, KeyDependsOnStageAndText) {
    const std::string a = FigureShaders::key({ShaderStage::Vertex, "x"}), b = FigureShaders::key({ShaderStage::Fragment, "x"}), c = FigureShaders::key({ShaderStage::Vertex, "y"});
    EXPECT_NE(a, b);
    EXPECT_NE(a, c);
    EXPECT_EQ(a, FigureShaders::key({ShaderStage::Vertex, "x"}));
}

TEST(FigureShaders, CompilesOnceWhenGlslcIsHere) {
    const fs::path d = folder("once");
    std::vector<std::vector<std::uint32_t>> out;
    std::string error;
    const std::vector<ShaderRequest> both = {{ShaderStage::Vertex, figure_test::kVertex}, {ShaderStage::Fragment, figure_test::kFragment}};
    FigureShaders first(d.u8string());
    if (!first.compile(both, out, error)) {
        std::printf("glslc が無いので、 組み立ての検査は行っていない: %s\n", error.c_str());
        return;
    }
    EXPECT_EQ(first.compiled(), 2u);
    FigureShaders second(d.u8string(), "/no/such/glslc");
    EXPECT_TRUE(second.compile(both, out, error));
    EXPECT_FALSE(first.compile({{ShaderStage::Fragment, "#version 450\nvoid main(){ oops }"}}, out, error));
    EXPECT_NE(error.find("oops"), std::string::npos);
    std::error_code ec;
    fs::remove_all(d, ec);
}
