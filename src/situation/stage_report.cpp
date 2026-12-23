// StageReport / StagePhase as text.

#include "ergo/situation/stage_director.h"

#include "json_util.h"

#include <utility>

namespace ergo::situation {

namespace {

namespace jsonm = ::ergo::common::jsonm;

jsonm::JsonValue count(std::size_t n) { return jsonm::JsonValue::make_number(static_cast<double>(n)); }

} // namespace

std::string to_json(const StageReport& report) {
    auto root = jsonm::JsonValue::make_object();
    root.set("recipe", jsonm::JsonValue::make_string(report.recipe_id));
    root.set("cleared", jsonm::JsonValue::make_bool(report.cleared));
    root.set("steps", count(report.steps));
    root.set("skipped", count(report.skipped));
    root.set("scenes_mounted", count(report.scenes_mounted));
    root.set("scenes_reused", count(report.scenes_reused));
    root.set("assets_loaded", count(report.assets_loaded));
    root.set("assets_reused", count(report.assets_reused));
    root.set("files_read", count(report.files_read));
    root.set("bytes_read", count(report.bytes_read));
    root.set("prepare_ms", jsonm::JsonValue::make_number(report.prepare_ms));
    root.set("apply_ms", jsonm::JsonValue::make_number(report.apply_ms));
    root.set("boundaries", count(report.boundaries));
    auto failures = jsonm::JsonValue::make_array();
    for (const StageFailure& failure : report.failures) {
        auto item = jsonm::JsonValue::make_object();
        item.set("step", jsonm::JsonValue::make_string(failure.step));
        item.set("target", jsonm::JsonValue::make_string(failure.target));
        item.set("reason", jsonm::JsonValue::make_string(failure.reason));
        item.set("fatal", jsonm::JsonValue::make_bool(failure.fatal));
        failures.push(std::move(item));
    }
    root.set("failures", std::move(failures));
    return jsonm::serialize(root);
}

const char* to_string(StagePhase phase) {
    switch (phase) {
        case StagePhase::Idle:      return "idle";
        case StagePhase::Preparing: return "preparing";
        case StagePhase::Ready:     return "ready";
        case StagePhase::Applied:   return "applied";
        case StagePhase::Failed:    return "failed";
    }
    return "idle";
}

} // namespace ergo::situation
