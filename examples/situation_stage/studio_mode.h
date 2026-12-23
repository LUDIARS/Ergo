#pragma once

// `--studio <host:port>`: connect to Ergo Studio's situation plugin and wait for requests,
// ticking at 60 Hz on the wall clock.

#include "session.h"

#include <cstdint>
#include <string>

namespace harbor_example {

/// Split "host:port". False for an empty host, a host over 255 characters, or a port outside 1..65535.
bool parse_endpoint(const std::string& text, std::string& host, uint16_t& port);

/// Runs until Ctrl+C, or for `seconds` when it is > 0. Returns 0, or 2 when this build has no link.
int run_studio(Session& session, const std::string& host, uint16_t port, double seconds);

} // namespace harbor_example
