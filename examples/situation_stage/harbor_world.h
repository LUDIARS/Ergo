#pragma once

// HarborWorld - the "game" of this example: a scene graph, one cast scene (the dock with a lamp,
// a gull and a ferry), two host variables and the facts it publishes every tick. It stands in for
// what a real host owns; the situation library only sees it through the stage doors.

#include "ergo/blackboard/blackboard.h"
#include "ergo/cast/scene.h"
#include "ergo/scene/scene.h"
#include "ergo/situation/facts.h"
#include "ergo/situation/stage_hosts.h"
#include "ergo/situation/stage_standard.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace harbor_example {

/// The asset door of this host: it only counts what it is handed (a real host would decode).
class AssetLog final : public ergo::situation::IAssetStage {
public:
    void on_asset_ready(const std::string& asset, const ergo::resource::LoadedResource& res) override;
    void on_asset_released(const std::string& asset) override;

    const std::vector<std::string>& held() const { return held_; }
    std::size_t bytes_received() const { return bytes_; }

private:
    std::vector<std::string> held_;
    std::size_t              bytes_ = 0;
};

class HarborWorld {
public:
    HarborWorld();
    ~HarborWorld();

    HarborWorld(const HarborWorld&)            = delete;
    HarborWorld& operator=(const HarborWorld&) = delete;

    // What the game itself decides.
    void set_area(std::string area) { area_ = std::move(area); }
    void set_hour(double hour) { hour_.set(hour); }
    void set_weather(std::string kind) { weather_ = std::move(kind); }
    void set_ferry(bool arriving) { ferry_arriving_ = arriving; }
    double hour() const { return hour_.get(); }

    /// Publish this tick's facts (a stage's overrides, if any, stay on top inside `facts`).
    void publish(ergo::situation::Facts& facts) const;

    /// The doors a stage may use on this world.
    ergo::situation::StageHosts hosts();

    const ergo::scene::SceneGraph& graph() const { return graph_; }
    const AssetLog& assets() const { return assets_; }

    /// One line for the console: mounted scenes, the dock and the variables.
    std::string describe() const;

private:
    std::string area_    = "harbor";
    std::string weather_ = "clear";
    bool        ferry_arriving_ = false;

    ergo::scene::SceneGraph graph_;
    ergo::actor::Actor      lamp_{"lamp"};
    ergo::actor::Actor      gull_{"gull"};
    ergo::actor::Actor      ferry_{"ferry"};
    ergo::cast::Scene       dock_{"dock"};
    ergo::blackboard::Property<double>  hour_{9.0};
    ergo::blackboard::Property<int32_t> crowd_{4};

    ergo::situation::SceneGraphStage scene_door_{&graph_};
    ergo::situation::CastStage       cast_door_;
    ergo::situation::BlackboardStage blackboard_door_{&ergo::blackboard::Engine::instance()};
    AssetLog                         assets_;
};

} // namespace harbor_example
