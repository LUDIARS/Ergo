#pragma once

// The run without arguments: a fixed list of facts through the runtime, then the three stage
// recipes twice in a row with their reports side by side.

#include "session.h"

namespace harbor_example {

/// Prints to stdout. With `check`, also compares what happened with what this example is meant
/// to show and returns 1 on a difference; otherwise returns 0.
int run_scripted(Session& session, bool check);

} // namespace harbor_example
