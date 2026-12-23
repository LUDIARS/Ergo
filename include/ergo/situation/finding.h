#pragma once

/// Finding - one result of loading or checking a situation set (codes SIT-C01 .. SIT-C09).

#include <cstdint>
#include <string>
#include <vector>

namespace ergo::situation {

enum class Severity : uint8_t { Warning, Error };

struct Finding {
    Severity    severity = Severity::Error;
    std::string code;        // "SIT-C01" ..
    std::string situation;   // definition / recipe id, or "" for the set
    std::string path;        // file or field the finding is about
    std::string message;
};

bool has_errors(const std::vector<Finding>& findings);
const char* to_string(Severity severity);

} // namespace ergo::situation
