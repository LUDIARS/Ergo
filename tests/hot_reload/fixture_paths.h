#pragma once
// Paths of the counter fixture modules. CMakeLists.txt defines them ($<TARGET_FILE:ergo_hot_fixture_*>).
// The empty fallbacks only let a standalone analysis of the test compile; a test run without the
// definitions fails at its first load (copy_failed).
#ifndef ERGO_HOT_FIXTURE_V1_PATH
#define ERGO_HOT_FIXTURE_V1_PATH ""
#endif
#ifndef ERGO_HOT_FIXTURE_V2_PATH
#define ERGO_HOT_FIXTURE_V2_PATH ""
#endif
#ifndef ERGO_HOT_FIXTURE_BAD_SIZE_PATH
#define ERGO_HOT_FIXTURE_BAD_SIZE_PATH ""
#endif
#ifndef ERGO_HOT_FIXTURE_BAD_ALIGN_PATH
#define ERGO_HOT_FIXTURE_BAD_ALIGN_PATH ""
#endif
#ifndef ERGO_HOT_FIXTURE_BAD_ABI_PATH
#define ERGO_HOT_FIXTURE_BAD_ABI_PATH ""
#endif
#ifndef ERGO_HOT_FIXTURE_NO_ENTRY_PATH
#define ERGO_HOT_FIXTURE_NO_ENTRY_PATH ""
#endif
