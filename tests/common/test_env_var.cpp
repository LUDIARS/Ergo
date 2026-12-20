#include "ergo/common/env_var.h"

#include <string>

#include "gtest/gtest.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <cstdlib>
#endif

namespace {

// Sets (or with nullptr removes) a variable of this process. On Windows the wide API, like env_var reads.
void set_variable(const wchar_t* wide_name, const char* name, const wchar_t* wide_value, const char* value) {
#ifdef _WIN32
    (void)name;
    (void)value;
    SetEnvironmentVariableW(wide_name, wide_value);
#else
    (void)wide_name;
    (void)wide_value;
    if (value) {
        setenv(name, value, 1);
    } else {
        unsetenv(name);
    }
#endif
}

} // namespace

TEST(CommonEnvVar, AnUnsetVariableReadsEmpty) {
    set_variable(L"ERGO_TEST_ENV_VAR_UNSET", "ERGO_TEST_ENV_VAR_UNSET", nullptr, nullptr);
    EXPECT_EQ(ergo::common::env_var("ERGO_TEST_ENV_VAR_UNSET"), std::string());
}

TEST(CommonEnvVar, ReadsTheValueAsUtf8) {
    // "dir-é-日本" in UTF-16 and UTF-8.
    set_variable(L"ERGO_TEST_ENV_VAR", "ERGO_TEST_ENV_VAR", L"dir-\u00e9-\u65e5\u672c",
                 "dir-\xc3\xa9-\xe6\x97\xa5\xe6\x9c\xac");
    EXPECT_EQ(ergo::common::env_var("ERGO_TEST_ENV_VAR"), std::string("dir-\xc3\xa9-\xe6\x97\xa5\xe6\x9c\xac"));
    set_variable(L"ERGO_TEST_ENV_VAR", "ERGO_TEST_ENV_VAR", nullptr, nullptr);
    EXPECT_EQ(ergo::common::env_var("ERGO_TEST_ENV_VAR"), std::string());
}
