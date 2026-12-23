#pragma once

// Session - everything one run of the example holds: the loaded situation set, the facts, the
// runtime, the world and the stage director, built from one data folder.
//
//   <data>/situation/   set.json keys.json facts.json assets.lock.json situations/ stages/
//   <data>/scenes/      the scene documents the recipes name
//   <data>/assets/      the files the asset lock names

#include "ergo/situation/facts.h"
#include "ergo/situation/load.h"
#include "ergo/situation/runtime.h"
#include "ergo/situation/stage_director.h"
#include "harbor_world.h"

#include <memory>
#include <string>

namespace harbor_example {

struct Session {
    std::string                  data_dir;
    ergo::situation::LoadResult  loaded;
    ergo::situation::Facts       facts;
    HarborWorld                  world;
    std::unique_ptr<ergo::situation::Runtime>       runtime;
    std::unique_ptr<ergo::situation::StageDirector> director;

    /// Load the set under `data` and build the runtime and the director. On failure prints the
    /// findings to stderr and returns false.
    bool open(const std::string& data);

    /// Read the definitions again and hand them to the running runtime (the tool's "reload").
    bool reload(std::string& err);

    /// One game tick: the stage's boundary, this tick's facts, then the runtime.
    void tick(double dt_ms);
};

/// Print the findings of a load (errors and warnings) to `stderr`.
void print_findings(const ergo::situation::LoadResult& loaded);

} // namespace harbor_example
