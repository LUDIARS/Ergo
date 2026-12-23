#pragma once

/// StageDirector - puts the world into a situation from a StageRecipe, fast.
///
///     ergo::situation::StageDirector director(runtime, facts, hosts, roots);
///     director.set_lock(lock);
///     director.request(recipe, err);        // any time
///     ...
///     director.tick_boundary();             // once per tick, between two ticks
///
/// How it is fast: only the difference to what is already set up is applied; parsed scene
/// documents and loaded asset bytes are kept and reused; reading and parsing happen before the
/// world is touched and the world changes in one tick boundary; every run reports what it read,
/// what it reused and how long it took.
///
/// Promises (spec/feature/module/situation.md):
///   STG-INV-02  only scenes this director mounted are unmounted
///   STG-INV-03  files are read only under StageRoots; a path that leaves a root is an error
///   STG-INV-04  the world is written only inside tick_boundary(); preparing never touches it
///   STG-INV-05  the same recipe requested twice in a row: the second run reads no file and
///               every item is skipped
///   STG-INV-06  after request_clear(), cast, variables and cameras are back to their values
///               from before the first stage
///   STG-INV-07  without ERGO_SITUATION_DEV the director does nothing; request() fails
///
/// Thread-compatible: the game's tick thread only. Preparing runs on the calling thread.

#include "ergo/situation/facts.h"
#include "ergo/situation/lock.h"
#include "ergo/situation/runtime.h"
#include "ergo/situation/stage_hosts.h"
#include "ergo/situation/stage_plan.h"
#include "ergo/situation/stage_recipe.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace ergo::situation {

/// The two folders a stage may read. Recipe scenes resolve under `scenes`, lock files under `assets`.
struct StageRoots {
    std::string scenes;
    std::string assets;
};

struct StageOptions {
    /// Bytes of loaded assets kept for reuse. Beyond it the least recently used ones that no
    /// current recipe holds are dropped.
    std::size_t cache_bytes = 256u * 1024u * 1024u;
    /// 0: finish preparing in one tick boundary. > 0: stop preparing once this many ms are
    /// spent and continue at the next boundary.
    double prepare_budget_ms = 0.0;
};

/// Largest files a stage reads.
constexpr std::size_t kMaxStageAssetBytes = 64u * 1024u * 1024u;
constexpr std::size_t kMaxStageSceneBytes = 8u * 1024u * 1024u;

enum class StagePhase : uint8_t { Idle, Preparing, Ready, Applied, Failed };

struct StageFailure {
    std::string step;     // to_string(StageOp), or "request"
    std::string target;
    std::string reason;
    bool        fatal = false;   // true: the run stopped here
};

struct StageReport {
    std::string recipe_id;            // "" for a clear
    bool        cleared         = false;
    std::size_t steps           = 0;  // steps applied
    std::size_t skipped         = 0;  // recipe items that already held
    std::size_t scenes_mounted  = 0;
    std::size_t scenes_reused   = 0;  // parsed documents taken from the cache
    std::size_t assets_loaded   = 0;  // read from disk
    std::size_t assets_reused   = 0;  // taken from the cache
    std::size_t files_read      = 0;
    std::size_t bytes_read      = 0;
    double      prepare_ms      = 0.0;
    double      apply_ms        = 0.0;
    std::size_t boundaries      = 0;  // tick boundaries the run took
    std::vector<StageFailure> failures;
};

std::string to_json(const StageReport& report);
const char* to_string(StagePhase phase);

class StageDirector {
public:
    StageDirector(Runtime& runtime, Facts& facts, StageHosts hosts, StageRoots roots, StageOptions options = {});
    ~StageDirector();

    StageDirector(const StageDirector&)            = delete;
    StageDirector& operator=(const StageDirector&) = delete;

    void set_lock(std::shared_ptr<const AssetLock> lock);

    /// Start preparing `recipe`. A request still preparing is dropped and replaced. False with a
    /// reason when the recipe cannot be staged at all: a build without ERGO_SITUATION_DEV, an
    /// unknown situation, or a path that leaves its root. Nothing is read or changed here.
    bool request(const StageRecipe& recipe, std::string& err);
    /// Undo the stage at the next tick boundary.
    void request_clear();
    /// Call between two ticks. Continues preparing, and once prepared applies in this one call.
    void tick_boundary();

    StagePhase         phase() const;
    const StageReport& last_report() const;
    /// Counts completed runs (stage or clear); a caller compares it to notice a new report.
    uint64_t report_serial() const;
    const StageState& state() const;

    /// The current world as a recipe, from what the doors can read: the scenes this director
    /// mounted, the registered cast scenes, the variables behind facts whose source is
    /// "blackboard", the fact overrides, the camera and the held assets.
    StageRecipe capture(const std::string& id, const std::string& situation) const;

    /// True when the host passed a go-to door.
    bool supports_goto() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace ergo::situation
