#include "ergo/hot_reload/module_check.h"

#include "gtest/gtest.h"

using ergo::hot_reload::check_code_name;
using ergo::hot_reload::check_module;
using ergo::hot_reload::CheckCode;
using ergo::hot_reload::StateLayout;

namespace {

struct State {
    double   a;
    uint32_t b;
};

void init_state(void*, const ErgoHostApi*) {}
void tick(void*, uint64_t, float, const ErgoHostApi*) {}

ErgoGameModule good_module() {
    ErgoGameModule game_module{};
    game_module.abi_version = ERGO_HOT_ABI_VERSION;
    game_module.state_size  = sizeof(State);
    game_module.state_align = alignof(State);
    game_module.name        = "test";
    game_module.init_state  = &init_state;
    game_module.tick        = &tick;
    return game_module;
}

const StateLayout kLayout{sizeof(State), alignof(State)};

} // namespace

TEST(HotModuleCheck, AcceptsAMatchingModule) {
    const ErgoGameModule game_module = good_module();
    const auto result = check_module(&game_module, kLayout);
    EXPECT_TRUE(result.ok());
    EXPECT_FALSE(result.needs_full_rebuild());
    EXPECT_TRUE(result.message.empty());
}

TEST(HotModuleCheck, OnReloadedIsOptional) {
    ErgoGameModule game_module = good_module();
    game_module.on_reloaded = nullptr;
    EXPECT_TRUE(check_module(&game_module, kLayout).ok());
}

TEST(HotModuleCheck, RefusesANullModule) {
    const auto result = check_module(nullptr, kLayout);
    EXPECT_EQ(result.code, CheckCode::NoModule);
    EXPECT_FALSE(result.needs_full_rebuild());
}

TEST(HotModuleCheck, AbiVersionMismatchNeedsAFullRebuild) {
    ErgoGameModule game_module = good_module();
    game_module.abi_version = ERGO_HOT_ABI_VERSION + 1;
    const auto result = check_module(&game_module, kLayout);
    EXPECT_EQ(result.code, CheckCode::AbiVersionMismatch);
    EXPECT_TRUE(result.needs_full_rebuild());
    EXPECT_NE(result.message.find("abi_version"), std::string::npos);
}

TEST(HotModuleCheck, StateSizeMismatchNeedsAFullRebuild) {
    ErgoGameModule game_module = good_module();
    game_module.state_size += 8;
    const auto result = check_module(&game_module, kLayout);
    EXPECT_EQ(result.code, CheckCode::StateSizeMismatch);
    EXPECT_TRUE(result.needs_full_rebuild());
    EXPECT_NE(result.message.find(std::to_string(sizeof(State))), std::string::npos);
}

TEST(HotModuleCheck, StateAlignMismatchNeedsAFullRebuild) {
    ErgoGameModule game_module = good_module();
    game_module.state_align *= 2;
    const auto result = check_module(&game_module, kLayout);
    EXPECT_EQ(result.code, CheckCode::StateAlignMismatch);
    EXPECT_TRUE(result.needs_full_rebuild());
}

TEST(HotModuleCheck, RequiresInitStateAndTick) {
    ErgoGameModule game_module = good_module();
    game_module.tick = nullptr;
    EXPECT_EQ(check_module(&game_module, kLayout).code, CheckCode::MissingFunction);
    game_module = good_module();
    game_module.init_state = nullptr;
    const auto result = check_module(&game_module, kLayout);
    EXPECT_EQ(result.code, CheckCode::MissingFunction);
    EXPECT_FALSE(result.needs_full_rebuild());
}

TEST(HotModuleCheck, CodeNamesAreStable) {
    EXPECT_EQ(std::string(check_code_name(CheckCode::Ok)), "ok");
    EXPECT_EQ(std::string(check_code_name(CheckCode::NoModule)), "no_module");
    EXPECT_EQ(std::string(check_code_name(CheckCode::AbiVersionMismatch)), "abi_version_mismatch");
    EXPECT_EQ(std::string(check_code_name(CheckCode::StateSizeMismatch)), "state_size_mismatch");
    EXPECT_EQ(std::string(check_code_name(CheckCode::StateAlignMismatch)), "state_align_mismatch");
    EXPECT_EQ(std::string(check_code_name(CheckCode::MissingFunction)), "missing_function");
}
