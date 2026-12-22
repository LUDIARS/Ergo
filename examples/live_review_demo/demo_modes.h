#pragma once
// live_review_demo: the two ways to run the demo (main.cpp chooses).

namespace lr_demo {

/// --check: no window, no GPU, no server. 0 = every check passed.
int run_check();

/// The window (GLFW + Vulkan through ergo_render). 0 = closed normally.
int run_window();

} // namespace lr_demo
