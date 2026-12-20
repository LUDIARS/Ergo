#pragma once
/// Reading environment variables, shared by Ergo's modules and tools (spec/feature/module/common.md).
#include <string>

namespace ergo::common {

/// The value of the environment variable `name` as UTF-8, empty when it is unset (callers treat unset
/// and empty alike). On Windows it is read with GetEnvironmentVariableW: the CRT's std::getenv is
/// deprecated there (C4996, an error under Lorica's /we4996) and returns the ANSI code page.
std::string env_var(const char* name);

} // namespace ergo::common
