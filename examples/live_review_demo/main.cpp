// live_review_demo — a host that opens a window to try the live review by hand (README.md):
// ergo_world_time, ergo_input (InputSystemGate), ergo_live_review_overlay and ergo_live_review_ui_kit together.
//   live_review_demo           the window
//   live_review_demo --check   the window-free self check
#include <cstdio>
#include <string>

#include "demo_modes.h"

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--check") return lr_demo::run_check();
        if (arg == "--help" || arg == "-h") {
            std::printf("usage: live_review_demo [--check]\n  see examples/live_review_demo/README.md\n");
            return 0;
        }
        std::fprintf(stderr, "live_review_demo: unknown argument %s\n", arg.c_str());
        return 2;
    }
    return lr_demo::run_window();
}
