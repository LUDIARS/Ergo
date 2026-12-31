#include "cli_args.h"

namespace ergo::situation_cli {

bool parse_args(int argc, const char* const* argv, CliArgs& out, std::string& err) {
    const struct { const char* name; std::string* target; } options[] = {
        {"--root", &out.root},
        {"--config", &out.config},
        {"--trace", &out.overrides.trace},
        {"--cards", &out.overrides.cards},
        {"--answers", &out.overrides.answers},
        {"--out", &out.overrides.out},
    };
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--check") {
            out.check = true;
            continue;
        }
        bool known = false;
        for (const auto& option : options) {
            if (arg != option.name) continue;
            known = true;
            if (i + 1 >= argc || argv[i + 1][0] == '\0') {
                err = arg + " needs a value";
                return false;
            }
            *option.target = argv[++i];
        }
        if (!known) {
            err = "unknown option '" + arg + "'";
            return false;
        }
    }
    if (out.root.empty() && !out.check) {   // never write into the source tree by accident
        err = "--root is needed unless --check is given";
        return false;
    }
    return true;
}

const char* usage_text() {
    return "usage: ergo_situation_cli --root dir [--config file] [--trace file] [--cards file] [--answers file] [--out dir]\n"
           "       ergo_situation_cli --check [--root dir] [--config file] ...\n"
           "  Cuts a trace into situations with its observation cards and writes the drafts below <root>/<out>.\n"
           "  --root    the folder everything is read from and written to (--check alone: the example of the source tree)\n"
           "  --config  the settings, relative to the root like every other path (default: analysis.json)\n"
           "  --check   write nothing; compare with the folder the settings name as `expected`\n"
           "exit code: 0 done / no difference, 1 an error or a difference, 2 wrong arguments\n";
}

} // namespace ergo::situation_cli
