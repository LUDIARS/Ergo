#pragma once
/// ergo_live_review_http: ITransport over ergo_http (curl). Built only when ERGO_BUILD_HTTP is ON.
/// §11: the URL must pass check_endpoint(), redirects are not followed, 10 s time-out, response ≤ 64 KiB.

#include <memory>

#include "ergo/http/client.hpp"
#include "ergo/live_review/transport.h"

namespace ergo::live_review {

/// `client` = the HTTP client to use; nullptr = ergo::http::make_curl_client().
std::unique_ptr<ITransport> make_http_transport(std::unique_ptr<ergo::http::IHttpClient> client = nullptr);

} // namespace ergo::live_review
