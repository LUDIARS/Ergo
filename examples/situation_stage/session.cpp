#include "session.h"

#include <cstdio>
#include <utility>

namespace harbor_example {

namespace sit = ergo::situation;

void print_findings(const sit::LoadResult& loaded) {
    for (const sit::Finding& finding : loaded.findings) {
        std::fprintf(stderr, "  %s %s %s%s%s: %s\n", sit::to_string(finding.severity), finding.code.c_str(),
                     finding.situation.c_str(), finding.situation.empty() ? "" : " ", finding.path.c_str(),
                     finding.message.c_str());
    }
}

bool Session::open(const std::string& data) {
    data_dir = data;
    loaded   = sit::load_set_from_dir(data_dir + "/situation");
    if (!loaded.ok()) {
        std::fprintf(stderr, "the situation set under '%s/situation' cannot be used:\n", data_dir.c_str());
        print_findings(loaded);
        return false;
    }
    runtime = std::make_unique<sit::Runtime>(loaded.set, loaded.lock);
    sit::StageRoots roots;
    roots.scenes = data_dir + "/scenes";
    roots.assets = data_dir + "/assets";
    director     = std::make_unique<sit::StageDirector>(*runtime, facts, world.hosts(), roots);
    director->set_lock(loaded.lock);
    return true;
}

bool Session::reload(std::string& err) {
    sit::LoadResult next = sit::load_set_from_dir(data_dir + "/situation");
    if (!next.ok() || !runtime->swap_set(next.set, next.lock)) {
        err = "the definitions have errors; the running set was kept";
        print_findings(next);
        return false;
    }
    director->set_lock(next.lock);
    loaded = std::move(next);
    return true;
}

void Session::tick(double dt_ms) {
    director->tick_boundary();
    world.publish(facts);
    runtime->tick(facts, dt_ms);
}

} // namespace harbor_example
