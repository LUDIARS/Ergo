#pragma once
/// Sending a submission to Praeforma (§5.2 ITransport, §11). The core decides the URL and the body; the
/// transport only moves bytes. `post` is called from the worker thread (EG-LR-5).

#include <cstddef>
#include <string>
#include <string_view>

namespace ergo::live_review {

struct TransportRequest {
    std::string url;    ///< validated with check_endpoint()
    std::string body;   ///< pf-live-review/1 JSON (the exact bytes stored in the outbox)
    std::string token;  ///< bearer token, may be empty. Never stored nor logged.
};

struct TransportResponse {
    int         status    = 0;      ///< HTTP status, 0 = no response (time-out / disconnect / refused)
    bool        timed_out = false;
    std::string body;               ///< at most kResponseLimitBytes
    std::string error;              ///< transport error text (no secrets)
};

class ITransport {
public:
    virtual ~ITransport() = default;
    virtual TransportResponse post(const TransportRequest& request) = 0;
};

/// §11: the only external input a module reads is Pf's response, capped here.
inline constexpr std::size_t kResponseLimitBytes = 64 * 1024;
/// §11: a request gives up after 10 seconds.
inline constexpr long kRequestTimeoutMs = 10'000;

enum class EndpointCheck {
    Ok,
    Empty,
    BadScheme,       ///< not http: / https:
    HttpNotLoopback, ///< http: is allowed for loopback hosts only
    Credentials,     ///< user:pass@
    QueryOrFragment,
    BadHost,
};

/// Checks a Pf base URL or a full endpoint URL against §11.
EndpointCheck check_endpoint(std::string_view url);

/// `<base>/api/projects/<project_id>/revision-tasks`; empty when the base fails check_endpoint() or the
/// project id is not [A-Za-z0-9_-]{1,128}.
std::string revision_tasks_url(std::string_view base_url, std::string_view project_id);

} // namespace ergo::live_review
