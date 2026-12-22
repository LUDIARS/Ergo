#include "ergo/live_review/http_transport.h"

#include <cctype>
#include <string>
#include <utility>

namespace ergo::live_review {

namespace {

bool is_timeout_error(const std::string& error) {
    for (std::size_t i = 0; i + 7 <= error.size(); ++i) {
        std::string word = error.substr(i, 7);
        for (char& c : word) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (word == "timeout" || word == "timed o") return true;
    }
    return false;
}

class HttpTransport final : public ITransport {
public:
    explicit HttpTransport(std::unique_ptr<http::IHttpClient> client) : client_(std::move(client)) {}

    TransportResponse post(const TransportRequest& request) override {
        TransportResponse out;
        if (check_endpoint(request.url) != EndpointCheck::Ok) {
            out.error = "endpoint refused (§11)";
            return out;
        }
        http::Request req;
        req.url              = request.url;
        req.method           = http::Method::Post;
        req.body             = request.body;
        req.content_type     = "application/json";
        req.timeout_ms       = kRequestTimeoutMs;
        req.follow_redirects = false;
        req.headers.emplace_back("Accept", "application/json");
        if (!request.token.empty()) req.headers.emplace_back("Authorization", "Bearer " + request.token);
        http::Response res = client_->send(req);
        if (!res.ok) {
            out.timed_out = is_timeout_error(res.error);
            out.error     = out.timed_out ? "timed out" : "transport error";
            return out;
        }
        out.status = static_cast<int>(res.status);
        out.body   = std::move(res.body);
        if (out.body.size() > kResponseLimitBytes) out.body.resize(kResponseLimitBytes);
        return out;
    }

private:
    std::unique_ptr<http::IHttpClient> client_;
};

} // namespace

std::unique_ptr<ITransport> make_http_transport(std::unique_ptr<http::IHttpClient> client) {
    if (!client) client = http::make_curl_client();
    return std::make_unique<HttpTransport>(std::move(client));
}

} // namespace ergo::live_review
