// Writes the landing game's scripted session, recorded with the correct build, as ergo-scenario-v1.
//   scenario_landing_record <out.json>    (stdout without an argument)
// tests/scenario/data/landing_sync.scenario.json is its output; test_scenario_landing_sync checks that a
// re-record gives the same bytes.
#include <fstream>
#include <iostream>
#include <string>

#include "ergo/scenario/scenario_json.h"
#include "landing_session.h"

int main(int argc, char** argv) {
    const std::string text =
        ergo::scenario::write_scenario(ergo::scenario::landing::record_session(ergo::scenario::landing::PhysicsConfig{}));
    if (argc < 2) {
        std::cout << text;
        return 0;
    }
    std::ofstream out(argv[1], std::ios::binary | std::ios::trunc);
    out << text;
    if (!out) {
        std::cerr << "scenario_landing_record: cannot write " << argv[1] << "\n";
        return 1;
    }
    return 0;
}
