#include "harbor_world.h"

#include <algorithm>
#include <cstdio>

namespace harbor_example {

namespace {

const char* kHourKey  = "clock.hour";
const char* kCrowdKey = "harbor.crowd";

} // namespace

void AssetLog::on_asset_ready(const std::string& asset, const ergo::resource::LoadedResource& res) {
    if (std::find(held_.begin(), held_.end(), asset) == held_.end()) held_.push_back(asset);
    bytes_ += res.bytes.size();
}

void AssetLog::on_asset_released(const std::string& asset) {
    held_.erase(std::remove(held_.begin(), held_.end(), asset), held_.end());
}

HarborWorld::HarborWorld() {
    // The dock before any stage: by day the gull is around, the lamp is off, no ferry.
    dock_.add(&lamp_, false);
    dock_.add(&gull_, true);
    dock_.add(&ferry_, false);
    dock_.activate();
    cast_door_.add(&dock_);
    ergo::blackboard::Engine::instance().register_property(kHourKey, &hour_, "harbor");
    ergo::blackboard::Engine::instance().register_property(kCrowdKey, &crowd_, "harbor");
}

HarborWorld::~HarborWorld() {
    ergo::blackboard::Engine::instance().unregister(kHourKey);
    ergo::blackboard::Engine::instance().unregister(kCrowdKey);
}

void HarborWorld::publish(ergo::situation::Facts& facts) const {
    using ergo::situation::Value;
    facts.set("area.name", Value::text(area_));
    facts.set("clock.hour", Value::number(hour_.get()));
    facts.set("weather.kind", Value::text(weather_));
    facts.set("event.ferry", Value::boolean(ferry_arriving_));
}

ergo::situation::StageHosts HarborWorld::hosts() {
    ergo::situation::StageHosts hosts;
    hosts.scenes     = &scene_door_;
    hosts.cast       = &cast_door_;
    hosts.blackboard = &blackboard_door_;
    hosts.camera     = &scene_door_;
    hosts.assets     = &assets_;
    // No go-to door: this world has no chapters to jump to.
    return hosts;
}

std::string HarborWorld::describe() const {
    std::string scenes;
    graph_.for_each_scene([&scenes](const ergo::scene::Scene& scene) {
        scenes += (scenes.empty() ? "" : ",") + scene.id();
    });
    std::string dock = dock_.active() ? "on" : "off";
    for (const ergo::cast::ActorEntry& entry : dock_.snapshot().entries) {
        dock += " " + entry.name + "=" + (entry.active ? "on" : "off");
    }
    char numbers[64];
    std::snprintf(numbers, sizeof(numbers), "hour=%g crowd=%d", hour_.get(), static_cast<int>(crowd_.get()));
    return "scenes=[" + scenes + "] dock=" + dock + " " + numbers;
}

} // namespace harbor_example
