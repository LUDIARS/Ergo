// examples/situation_stage - situations and staging on a fictional harbor, without a window.
//
//   ergo_example_situation_stage                      the fixed story, then the three recipes twice
//   ergo_example_situation_stage --check              the same, and exit 1 when it differs from what is expected
//   ergo_example_situation_stage --studio host:port   connect to Ergo Studio and wait for requests
//   ... --data <dir>                                  use another data folder (default: the one in the source tree)
//   ... --seconds <n>                                 with --studio: stop after n seconds

#include "scripted_run.h"
#include "session.h"
#include "studio_mode.h"

#include <cstdio>
#include <cstdlib>
#include <string>

#ifndef SITUATION_EXAMPLE_DATA_DIR
#define SITUATION_EXAMPLE_DATA_DIR "data"
#endif

namespace {

void usage() {
    std::fprintf(stderr, "usage: ergo_example_situation_stage [--check] [--studio host:port [--seconds n]] "
                         "[--data dir]\n");
}

} // namespace

int main(int argc, char** argv) {
    std::string data   = SITUATION_EXAMPLE_DATA_DIR;
    std::string studio;
    bool        check   = false;
    double      seconds = 0.0;
    for (int i = 1; i < argc; ++i) {
        const std::string arg  = argv[i];
        const bool        more = i + 1 < argc;
        if (arg == "--check") {
            check = true;
        } else if (arg == "--studio" && more) {
            studio = argv[++i];
        } else if (arg == "--data" && more) {
            data = argv[++i];
        } else if (arg == "--seconds" && more) {
            seconds = std::strtod(argv[++i], nullptr);
            if (!(seconds >= 0.0) || seconds > 86400.0) {
                usage();
                return 2;
            }
        } else {
            usage();
            return 2;
        }
    }

    harbor_example::Session session;
    if (!session.open(data)) return 1;
    // Warnings (a shared priority, an unresolved need ...) do not stop the run but are worth seeing.
    harbor_example::print_findings(session.loaded);

    if (studio.empty()) return harbor_example::run_scripted(session, check);

    std::string host;
    uint16_t    port = 0;
    if (!harbor_example::parse_endpoint(studio, host, port)) {
        std::fprintf(stderr, "--studio needs host:port (port 1..65535)\n");
        return 2;
    }
    return harbor_example::run_studio(session, host, port, seconds);
}
