// HotModuleHost against real shared libraries: the counter fixture built as v1 / v2 and as each kind of refusal
// (tests/hot_reload/fixtures/counter_module.cpp). The "build output" is a file in a temp dir that the tests
// overwrite with one fixture or another, the way a rebuild would.
#include "ergo/hot_reload/hot_module_host.h"

#include <cstdint>
#include <string>
#include <vector>

#include "counter_state.h"
#include "ergo/hot_reload/config_store.h"
#include "fixture_paths.h"
#include "gtest/gtest.h"
#include "temp_dir.h"

using ergo::hot_reload::ConfigStore;
using ergo::hot_reload::HostOptions;
using ergo::hot_reload::HotModuleHost;
using ergo::hot_reload::ReloadStatus;
using ergo::hot_reload::StateLayout;
using ergo_hot_reload_test::TempDir;

namespace fs = std::filesystem;

namespace {

struct Event {
    std::string module;
    std::string event;
    double      value;
};

struct HostContext {
    ConfigStore              config;
    std::vector<std::string> logs;
    std::vector<Event>       events;
};

ErgoHostApi make_api(HostContext& ctx) {
    ErgoHostApi api{};
    api.abi_version = ERGO_HOT_ABI_VERSION;
    api.struct_size = sizeof(ErgoHostApi);
    api.ctx         = &ctx;
    api.log = [](void* context, int, const char* text) {
        static_cast<HostContext*>(context)->logs.emplace_back(text);
    };
    api.buttons = [](void*) -> uint32_t {
        return 0;
    };
    api.axis = [](void*, uint32_t) -> float {
        return 0.0f;
    };
    api.random_u32 = [](void*) -> uint32_t {
        return 4;
    };
    api.config_number = [](void* context, const char* key, double fallback) {
        return static_cast<HostContext*>(context)->config.number(key, fallback);
    };
    api.emit = [](void* context, const char* module, const char* event, double value) {
        static_cast<HostContext*>(context)->events.push_back({module, event, value});
    };
    return api;
}

constexpr StateLayout kLayout{sizeof(CounterState), alignof(CounterState)};

/// A temp "build output" that tests replace with fixtures, and a host loading it.
class HostFixture : public ::testing::Test {
protected:
    HostFixture()
        : dir_("host"),
          module_file_(dir_.path() / ("game" + fs::path(ERGO_HOT_FIXTURE_V1_PATH).extension().string())),
          host_(HostOptions{module_file_, dir_.path() / "shadow", kLayout}, make_api(ctx_)) {}

    void build(const char* fixture_path) {
        fs::copy_file(fixture_path, module_file_, fs::copy_options::overwrite_existing);
    }

    CounterState& state() { return *host_.state_as<CounterState>(); }

    void ticks(int n) {
        for (int i = 0; i < n; ++i) host_.tick(next_tick_++, 1.0f / 60.0f);
    }

    std::size_t shadow_files() const {
        std::size_t n = 0;
        std::error_code ec;
        for (const auto& entry : fs::directory_iterator(dir_.path() / "shadow", ec)) {
            (void)entry;
            ++n;
        }
        return n;
    }

    TempDir       dir_;
    fs::path      module_file_;
    HostContext   ctx_;
    HotModuleHost host_;
    std::uint64_t next_tick_ = 1;
};

} // namespace

TEST_F(HostFixture, LoadsTheFirstGenerationAndInitialisesTheState) {
    build(ERGO_HOT_FIXTURE_V1_PATH);
    const auto report = host_.load_initial();
    ASSERT_EQ(report.status, ReloadStatus::Applied);
    EXPECT_EQ(report.generation, 1u);
    EXPECT_TRUE(host_.has_module());
    EXPECT_EQ(std::string(host_.module_name()), "counter_v1");
    ASSERT_NE(host_.state_as<CounterState>(), nullptr);
    EXPECT_EQ(state().init_calls, 1u);
    ASSERT_EQ(ctx_.logs.size(), 1u);
    EXPECT_EQ(ctx_.logs[0], "counter: init");

    ticks(3);
    EXPECT_EQ(state().value, 3);
    EXPECT_EQ(state().ticks, 3u);
    EXPECT_EQ(state().last_tick, 3u);
    ASSERT_EQ(ctx_.events.size(), 3u);
    EXPECT_EQ(ctx_.events.back().module, "score");
    EXPECT_DOUBLE_EQ(ctx_.events.back().value, 3.0);
}

TEST_F(HostFixture, TheBuildOutputIsNeverLoadedInPlace) {
    build(ERGO_HOT_FIXTURE_V1_PATH);
    ASSERT_EQ(host_.load_initial().status, ReloadStatus::Applied);
    // A rebuild can replace or delete the output while the module runs (a loaded DLL would be locked).
    std::error_code ec;
    EXPECT_TRUE(fs::remove(module_file_, ec));
    EXPECT_EQ(shadow_files(), 1u);
    ticks(1);
    EXPECT_EQ(state().value, 1);
}

TEST_F(HostFixture, ASwapAtTheTickBoundaryKeepsTheState) {
    build(ERGO_HOT_FIXTURE_V1_PATH);
    ASSERT_EQ(host_.load_initial().status, ReloadStatus::Applied);
    ticks(3);
    void* const state_before = host_.state();

    build(ERGO_HOT_FIXTURE_V2_PATH);
    const auto staged = host_.stage_reload();
    ASSERT_EQ(staged.status, ReloadStatus::Pending);
    EXPECT_EQ(staged.generation, 1u);  // still running generation 1
    EXPECT_TRUE(host_.has_pending());

    ticks(1);                          // staged, not applied: the old module still runs
    EXPECT_EQ(state().value, 4);
    EXPECT_EQ(std::string(host_.module_name()), "counter_v1");

    const auto applied = host_.apply_pending();
    ASSERT_EQ(applied.status, ReloadStatus::Applied);
    EXPECT_EQ(applied.generation, 2u);
    EXPECT_EQ(host_.generation(), 2u);
    EXPECT_FALSE(host_.has_pending());
    EXPECT_EQ(std::string(host_.module_name()), "counter_v2");
    EXPECT_EQ(host_.state(), state_before);
    EXPECT_EQ(state().reloads, 1u);    // on_reloaded ran once
    EXPECT_EQ(state().init_calls, 1u); // init_state did not run again

    ticks(1);
    EXPECT_EQ(state().value, 14);      // continued from 4 with the new step
    EXPECT_EQ(state().ticks, 5u);
    EXPECT_EQ(shadow_files(), 1u);     // the old generation's copy is gone
}

TEST_F(HostFixture, ApplyWithNothingPendingIsANoOp) {
    build(ERGO_HOT_FIXTURE_V1_PATH);
    ASSERT_EQ(host_.load_initial().status, ReloadStatus::Applied);
    const auto report = host_.apply_pending();
    EXPECT_EQ(report.status, ReloadStatus::NothingPending);
    EXPECT_EQ(report.generation, 1u);
}

TEST_F(HostFixture, ANewerBuildReplacesAnOlderPendingOne) {
    build(ERGO_HOT_FIXTURE_V1_PATH);
    ASSERT_EQ(host_.load_initial().status, ReloadStatus::Applied);
    build(ERGO_HOT_FIXTURE_V2_PATH);
    ASSERT_EQ(host_.stage_reload().status, ReloadStatus::Pending);
    build(ERGO_HOT_FIXTURE_V1_PATH);
    ASSERT_EQ(host_.stage_reload().status, ReloadStatus::Pending);
    const auto report = host_.apply_pending();
    EXPECT_EQ(report.generation, 3u);
    EXPECT_EQ(std::string(host_.module_name()), "counter_v1");
    EXPECT_EQ(shadow_files(), 1u);
}

TEST_F(HostFixture, AFailedStageDoesNotDropTheEarlierPendingModule) {
    build(ERGO_HOT_FIXTURE_V1_PATH);
    ASSERT_EQ(host_.load_initial().status, ReloadStatus::Applied);
    build(ERGO_HOT_FIXTURE_V2_PATH);
    ASSERT_EQ(host_.stage_reload().status, ReloadStatus::Pending);
    build(ERGO_HOT_FIXTURE_BAD_SIZE_PATH);
    EXPECT_EQ(host_.stage_reload().status, ReloadStatus::KeptOld);
    const auto report = host_.apply_pending();
    EXPECT_EQ(report.status, ReloadStatus::Applied);
    EXPECT_EQ(report.generation, 2u);  // the v2 copy, not the refused generation 3
    EXPECT_EQ(std::string(host_.module_name()), "counter_v2");
}

/// A refused build keeps the old module running on the same state, and leaves no copy behind.
class HostRefusal : public HostFixture {
protected:
    void expect_refused(const char* fixture, const char* code, bool needs_full_rebuild) {
        build(ERGO_HOT_FIXTURE_V1_PATH);
        ASSERT_EQ(host_.load_initial().status, ReloadStatus::Applied);
        ticks(2);

        build(fixture);
        const auto report = host_.stage_reload();
        EXPECT_EQ(report.status, ReloadStatus::KeptOld);
        EXPECT_EQ(report.code, std::string(code));
        EXPECT_FALSE(report.message.empty());
        EXPECT_EQ(report.needs_full_rebuild, needs_full_rebuild);
        EXPECT_FALSE(host_.has_pending());
        EXPECT_EQ(host_.apply_pending().status, ReloadStatus::NothingPending);

        ticks(1);
        EXPECT_EQ(state().value, 3);
        EXPECT_EQ(host_.generation(), 1u);
        EXPECT_EQ(std::string(host_.module_name()), "counter_v1");
        EXPECT_EQ(shadow_files(), 1u);  // the refused copy was unloaded and deleted
    }
};

TEST_F(HostRefusal, StateSizeMismatch) {
    expect_refused(ERGO_HOT_FIXTURE_BAD_SIZE_PATH, "state_size_mismatch", true);
}

TEST_F(HostRefusal, StateAlignMismatch) {
    expect_refused(ERGO_HOT_FIXTURE_BAD_ALIGN_PATH, "state_align_mismatch", true);
}

TEST_F(HostRefusal, AbiVersionMismatch) {
    expect_refused(ERGO_HOT_FIXTURE_BAD_ABI_PATH, "abi_version_mismatch", true);
}

TEST_F(HostRefusal, NoEntryPoint) {
    expect_refused(ERGO_HOT_FIXTURE_NO_ENTRY_PATH, "no_entry_point", false);
}

TEST_F(HostFixture, AMissingBuildOutputIsACopyFailure) {
    build(ERGO_HOT_FIXTURE_V1_PATH);
    ASSERT_EQ(host_.load_initial().status, ReloadStatus::Applied);
    fs::remove(module_file_);
    const auto report = host_.stage_reload();
    EXPECT_EQ(report.status, ReloadStatus::KeptOld);
    EXPECT_EQ(report.code, "copy_failed");
    EXPECT_FALSE(report.needs_full_rebuild);
}

TEST_F(HostFixture, AFileThatIsNotALibraryIsALoadFailure) {
    build(ERGO_HOT_FIXTURE_V1_PATH);
    ASSERT_EQ(host_.load_initial().status, ReloadStatus::Applied);
    ergo_hot_reload_test::write_text(module_file_, "not a shared library");
    const auto report = host_.stage_reload();
    EXPECT_EQ(report.status, ReloadStatus::KeptOld);
    EXPECT_EQ(report.code, "load_failed");
    EXPECT_EQ(shadow_files(), 1u);
}

TEST_F(HostFixture, AFirstLoadThatFailsLeavesNoModule) {
    build(ERGO_HOT_FIXTURE_BAD_SIZE_PATH);
    const auto report = host_.load_initial();
    EXPECT_EQ(report.status, ReloadStatus::KeptOld);
    EXPECT_EQ(report.code, "state_size_mismatch");
    EXPECT_TRUE(report.needs_full_rebuild);
    EXPECT_FALSE(host_.has_module());
    EXPECT_EQ(host_.state(), nullptr);
    EXPECT_EQ(host_.generation(), 0u);
    host_.tick(1, 1.0f / 60.0f);  // no module: nothing runs
    EXPECT_TRUE(ctx_.events.empty());
}

TEST_F(HostFixture, LoadInitialRunsOnce) {
    build(ERGO_HOT_FIXTURE_V1_PATH);
    ASSERT_EQ(host_.load_initial().status, ReloadStatus::Applied);
    ticks(2);
    const auto report = host_.load_initial();
    EXPECT_EQ(report.status, ReloadStatus::KeptOld);
    EXPECT_EQ(report.code, "already_loaded");
    EXPECT_EQ(state().value, 2);
    EXPECT_EQ(state().init_calls, 1u);
}

TEST_F(HostFixture, ConfigValuesReachTheModuleAtTheBoundary) {
    build(ERGO_HOT_FIXTURE_V1_PATH);
    ASSERT_EQ(host_.load_initial().status, ReloadStatus::Applied);
    ticks(1);
    EXPECT_DOUBLE_EQ(state().gain, 1.0);  // fallback
    std::string error;
    ASSERT_TRUE(ctx_.config.stage_text(R"({"gain": 2.5})", error));
    ticks(1);
    EXPECT_DOUBLE_EQ(state().gain, 1.0);  // staged only
    ctx_.config.apply_pending();
    ticks(1);
    EXPECT_DOUBLE_EQ(state().gain, 2.5);
}

TEST(HotModuleHost, ShadowCopiesAreRemovedWithTheHost) {
    const TempDir dir("host_cleanup");
    const auto module_file = dir.path() / ("game" + fs::path(ERGO_HOT_FIXTURE_V1_PATH).extension().string());
    fs::copy_file(ERGO_HOT_FIXTURE_V1_PATH, module_file);
    HostContext ctx;
    {
        HotModuleHost host(HostOptions{module_file, dir.path() / "shadow", kLayout}, make_api(ctx));
        ASSERT_EQ(host.load_initial().status, ReloadStatus::Applied);
        fs::copy_file(ERGO_HOT_FIXTURE_V2_PATH, module_file, fs::copy_options::overwrite_existing);
        ASSERT_EQ(host.stage_reload().status, ReloadStatus::Pending);  // current + pending: two copies
    }
    std::size_t left = 0;
    for (const auto& entry : fs::directory_iterator(dir.path() / "shadow")) {
        (void)entry;
        ++left;
    }
    EXPECT_EQ(left, 0u);
}

TEST(HotModuleHost, TheStateHonoursAnAlignmentAboveTheDefault) {
    // The bad_align fixture declares twice CounterState's alignment; a host built for that layout accepts it.
    const TempDir dir("host_align");
    const auto module_file = dir.path() / ("game" + fs::path(ERGO_HOT_FIXTURE_BAD_ALIGN_PATH).extension().string());
    fs::copy_file(ERGO_HOT_FIXTURE_BAD_ALIGN_PATH, module_file);
    const StateLayout wide{sizeof(CounterState), alignof(CounterState) * 2};
    HostContext ctx;
    HotModuleHost host(HostOptions{module_file, dir.path() / "shadow", wide}, make_api(ctx));
    ASSERT_EQ(host.load_initial().status, ReloadStatus::Applied);
    const auto address = reinterpret_cast<std::uintptr_t>(host.state());
    EXPECT_EQ(address % wide.align, 0u);
    host.tick(1, 1.0f / 60.0f);
    EXPECT_EQ(static_cast<const CounterState*>(host.state())->value, 1);
}

TEST(HotModuleHost, StateAsChecksTheLayout) {
    const TempDir dir("host_layout");
    HostContext ctx;
    HotModuleHost host(HostOptions{dir.path() / "none", dir.path() / "shadow", kLayout}, make_api(ctx));
    EXPECT_EQ(host.state_as<CounterState>(), nullptr);  // nothing loaded yet
    EXPECT_EQ(host.state_as<double>(), nullptr);        // wrong layout
}

TEST(HotModuleHost, RefusesAnInvalidLayout) {
    const TempDir dir("host_bad_layout");
    HostContext ctx;
    HotModuleHost host(HostOptions{dir.path() / "none", dir.path() / "shadow", StateLayout{16, 3}}, make_api(ctx));
    const auto report = host.load_initial();
    EXPECT_EQ(report.status, ReloadStatus::KeptOld);
    EXPECT_EQ(report.code, "invalid_layout");
}
