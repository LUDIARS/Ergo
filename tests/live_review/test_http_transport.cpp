// ergo_live_review_http (§11): no redirects, 10 s, JSON, bearer token, endpoint refused before sending,
// response capped at 64 KiB. Uses a fake ergo::http::IHttpClient (no network).
#include <memory>
#include <string>
#include <vector>

#include "ergo/live_review/http_transport.h"
#include "gtest/gtest.h"

using namespace ergo::live_review;

namespace {

struct Seen {
    std::vector<ergo::http::Request> requests;
};

class FakeClient final : public ergo::http::IHttpClient {
public:
    FakeClient(std::shared_ptr<Seen> seen, ergo::http::Response answer)
        : seen_(std::move(seen)), answer_(std::move(answer)) {}
    ergo::http::Response send(const ergo::http::Request& req) override {
        seen_->requests.push_back(req);
        return answer_;
    }

private:
    std::shared_ptr<Seen> seen_;
    ergo::http::Response  answer_;
};

std::unique_ptr<ITransport> transport(std::shared_ptr<Seen> seen, ergo::http::Response answer) {
    return make_http_transport(std::make_unique<FakeClient>(std::move(seen), std::move(answer)));
}

} // namespace

TEST(LiveReviewHttp, RequestFollowsSection11) {
    auto seen = std::make_shared<Seen>();
    ergo::http::Response ok;
    ok.ok     = true;
    ok.status = 201;
    ok.body   = "{\"id\":\"t\"}";
    auto t = transport(seen, ok);
    const TransportResponse r = t->post(TransportRequest{"https://pf.example.com/api/projects/p/revision-tasks", "{}", "secret"});
    EXPECT_EQ(r.status, 201);
    ASSERT_EQ(seen->requests.size(), std::size_t{1});
    const ergo::http::Request& req = seen->requests[0];
    EXPECT_FALSE(req.follow_redirects);
    EXPECT_EQ(req.timeout_ms, 10000L);
    EXPECT_EQ(req.content_type, std::string("application/json"));
    bool auth = false;
    for (const auto& [k, v] : req.headers) auth = auth || (k == "Authorization" && v == "Bearer secret");
    EXPECT_TRUE(auth);
}

TEST(LiveReviewHttp, RefusedEndpointIsNotSent) {
    auto seen = std::make_shared<Seen>();
    auto t = transport(seen, ergo::http::Response{});
    const TransportResponse r = t->post(TransportRequest{"http://pf.example.com/x", "{}", ""});
    EXPECT_EQ(r.status, 0);
    EXPECT_TRUE(seen->requests.empty());
}

TEST(LiveReviewHttp, NoTokenNoHeaderAndBodyCapped) {
    auto seen = std::make_shared<Seen>();
    ergo::http::Response big;
    big.ok     = true;
    big.status = 400;
    big.body   = std::string(200 * 1024, 'x');
    auto t = transport(seen, big);
    const TransportResponse r = t->post(TransportRequest{"http://127.0.0.1:9/x", "{}", ""});
    EXPECT_EQ(r.body.size(), kResponseLimitBytes);
    for (const auto& [k, v] : seen->requests[0].headers) EXPECT_TRUE(k != "Authorization");
}

TEST(LiveReviewHttp, TransportFailureHasNoStatus) {
    auto seen = std::make_shared<Seen>();
    ergo::http::Response fail;
    fail.ok    = false;
    fail.error = "Operation timed out after 10000 milliseconds";
    auto t = transport(seen, fail);
    const TransportResponse r = t->post(TransportRequest{"https://pf.example.com/x", "{}", ""});
    EXPECT_EQ(r.status, 0);
    EXPECT_TRUE(r.timed_out);
}
