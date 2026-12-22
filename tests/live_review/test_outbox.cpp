// Outbox: the §5.3 result table, back-off, 20 entries / 64 MiB, stored before sent (EG-LR-3).
#include <string>

#include "ergo/io/file.h"
#include "ergo/live_review/outbox.h"
#include "ergo/live_review/session.h"
#include "fakes.h"
#include "gtest/gtest.h"

using namespace ergo::live_review;
using namespace lrtest;

namespace {

TransportResponse status(int s) {
    TransportResponse r;
    r.status = s;
    return r;
}

std::string id_n(int n) {
    char buf[40];
    std::snprintf(buf, sizeof(buf), "00000000-0000-4000-8000-%012d", n);
    return buf;
}

} // namespace

TEST(LiveReviewOutbox, ResultTable) {
    EXPECT_TRUE(classify_response(status(201)) == SendOutcome::Delivered);
    EXPECT_TRUE(classify_response(status(200)) == SendOutcome::Delivered);
    for (int s : {400, 404, 409, 413}) EXPECT_TRUE(classify_response(status(s)) == SendOutcome::Failed);
    EXPECT_TRUE(classify_response(status(302)) == SendOutcome::Failed);  // redirects are not followed
    for (int s : {401, 403}) EXPECT_TRUE(classify_response(status(s)) == SendOutcome::NeedsConfig);
    for (int s : {429, 500, 502, 503, 599}) EXPECT_TRUE(classify_response(status(s)) == SendOutcome::Retry);
    EXPECT_TRUE(classify_response(status(0)) == SendOutcome::Retry);  // time-out / disconnect
    TransportResponse timed_out;
    timed_out.timed_out = true;
    EXPECT_TRUE(classify_response(timed_out) == SendOutcome::Retry);
}

TEST(LiveReviewOutbox, BackoffDoublesUpToOneHour) {
    EXPECT_DOUBLE_EQ(retry_delay_seconds(1), 5.0);
    EXPECT_DOUBLE_EQ(retry_delay_seconds(2), 10.0);
    EXPECT_DOUBLE_EQ(retry_delay_seconds(3), 20.0);
    EXPECT_DOUBLE_EQ(retry_delay_seconds(10), 2560.0);
    EXPECT_DOUBLE_EQ(retry_delay_seconds(11), 3600.0);
    EXPECT_DOUBLE_EQ(retry_delay_seconds(40), 3600.0);
}

TEST(LiveReviewOutbox, EntryLifecycle) {
    const std::string dir = fresh_dir("outbox_lifecycle") + "/outbox";
    Outbox box(dir);
    ASSERT_TRUE(box.add(id_n(1), "{\"a\":1}") == Outbox::AddResult::Added);
    ASSERT_TRUE(box.add(id_n(2), "{\"a\":2}") == Outbox::AddResult::Added);
    ASSERT_TRUE(box.add(id_n(3), "{\"a\":3}") == Outbox::AddResult::Added);
    EXPECT_TRUE(ergo::io::exists(dir + "/" + id_n(1) + ".json"));

    EXPECT_EQ(box.take_due(0.0).size(), std::size_t{3});
    EXPECT_TRUE(box.take_due(0.0).empty());  // already sending

    EXPECT_TRUE(box.on_response(id_n(1), status(201), 0.0) == SendOutcome::Delivered);
    EXPECT_FALSE(ergo::io::exists(dir + "/" + id_n(1) + ".json"));
    EXPECT_TRUE(box.find(id_n(1)) == nullptr);

    EXPECT_TRUE(box.on_response(id_n(2), status(409), 0.0) == SendOutcome::Failed);
    EXPECT_TRUE(box.find(id_n(2))->state == OutboxState::Failed);
    EXPECT_TRUE(ergo::io::exists(dir + "/" + id_n(2) + ".json"));  // kept with the reason
    EXPECT_FALSE(box.find(id_n(2))->reason.empty());

    EXPECT_TRUE(box.on_response(id_n(3), status(503), 10.0) == SendOutcome::Retry);
    EXPECT_TRUE(box.take_due(14.9).empty());
    ASSERT_EQ(box.take_due(15.0).size(), std::size_t{1});  // 5 s later
    EXPECT_TRUE(box.on_response(id_n(3), status(503), 15.0) == SendOutcome::Retry);
    EXPECT_DOUBLE_EQ(box.find(id_n(3))->next_attempt_at, 25.0);  // then 10 s

    EXPECT_TRUE(box.take_due(1000.0).size() == 1u);  // the failed one is never resent by itself
    EXPECT_TRUE(box.discard(id_n(2)));
    EXPECT_FALSE(ergo::io::exists(dir + "/" + id_n(2) + ".json"));
}

TEST(LiveReviewOutbox, NeedsConfigWaitsForManualResend) {
    Outbox box(fresh_dir("outbox_auth") + "/outbox");
    ASSERT_TRUE(box.add(id_n(1), "{}") == Outbox::AddResult::Added);
    box.take_due(0.0);
    EXPECT_TRUE(box.on_response(id_n(1), status(401), 0.0) == SendOutcome::NeedsConfig);
    EXPECT_TRUE(box.take_due(1e9).empty());
    box.retry_all();
    EXPECT_EQ(box.take_due(0.0).size(), std::size_t{1});
}

TEST(LiveReviewOutbox, LimitsTwentyEntriesAnd64MiB) {
    Outbox box(fresh_dir("outbox_limits") + "/outbox");
    for (int i = 1; i <= 20; ++i) ASSERT_TRUE(box.add(id_n(i), "{}") == Outbox::AddResult::Added);
    EXPECT_FALSE(box.can_accept(1));
    EXPECT_TRUE(box.add(id_n(21), "{}") == Outbox::AddResult::Full);

    Outbox big(fresh_dir("outbox_bytes") + "/outbox");
    EXPECT_TRUE(big.can_accept(Outbox::kMaxBytes));
    EXPECT_FALSE(big.can_accept(Outbox::kMaxBytes + 1));
}

TEST(LiveReviewOutbox, LoadsWhatAnEarlierRunLeft) {
    const std::string dir = fresh_dir("outbox_reload") + "/outbox";
    {
        Outbox first(dir);
        ASSERT_TRUE(first.add(id_n(1), "{\"same\":\"bytes\"}") == Outbox::AddResult::Added);
    }
    ergo::io::write_file(dir + "/notes.txt", "ignored");
    Outbox second(dir);
    EXPECT_EQ(second.load_existing(), std::size_t{1});
    ASSERT_TRUE(second.find(id_n(1)) != nullptr);
    EXPECT_EQ(second.find(id_n(1))->body, std::string("{\"same\":\"bytes\"}"));
}

namespace {

struct SessionRig {
    FakePause                     pause;
    FakeTransport                 transport;
    std::shared_ptr<InlineRunner> runner = std::make_shared<InlineRunner>();
    std::string                   dir;

    Config config(const std::string& name) {
        dir = fresh_dir(name);
        transport.outbox_dir = dir + "/outbox";
        Config c;
        c.enabled       = true;
        c.praeforma_url = "http://127.0.0.1:4000";
        c.project_id    = "proj";
        c.storage_dir   = dir;
        c.app_name      = "Test";
        return c;
    }
    SessionDeps deps() {
        SessionDeps d;
        d.pause       = &pause;
        d.transport   = &transport;
        d.runner      = runner;
        d.new_uuid    = counting_uuid();
        d.now_iso8601 = [] { return std::string("2026-12-22T00:00:00.000Z"); };
        return d;
    }
};

void annotate(Session& s) {
    s.set_viewport(Viewport{100, 100, 1.0f});
    s.enter_redline();
    ASSERT_TRUE(s.add_select(RectPx{10, 10, 20, 20}, nullptr, "note") == AddResult::Added);
}

} // namespace

TEST(LiveReviewOutbox, SessionStoresBeforeSendingAndResendsSameBytes) {
    SessionRig rig;
    rig.transport.script = {status(503), TransportResponse{201, false, "{\"id\":\"task-1\"}", {}}};
    Session s(rig.config("session_resend"), rig.deps());
    annotate(s);
    ASSERT_TRUE(s.submit() == SubmitResult::Queued);
    EXPECT_TRUE(s.annotations().empty());

    s.tick(0.016f);  // first send: 503
    ASSERT_EQ(rig.transport.requests.size(), std::size_t{1});
    EXPECT_TRUE(rig.transport.file_existed[0]);  // EG-LR-3: written before it was sent
    s.tick(0.016f);  // the result arrives; resend waits 5 s
    EXPECT_EQ(rig.transport.requests.size(), std::size_t{1});
    s.tick(5.0f);
    s.tick(0.016f);
    ASSERT_EQ(rig.transport.requests.size(), std::size_t{2});
    EXPECT_EQ(rig.transport.requests[0].body, rig.transport.requests[1].body);
    EXPECT_EQ(rig.transport.requests[0].url, std::string("http://127.0.0.1:4000/api/projects/proj/revision-tasks"));
    s.tick(0.016f);
    EXPECT_TRUE(s.outbox().empty());  // 201: deleted
    EXPECT_FALSE(ergo::io::exists(rig.transport.outbox_dir + "/00000000-0000-4000-8000-000000000001.json"));
    EXPECT_EQ(s.status().last_task_id, std::string("task-1"));
}

TEST(LiveReviewOutbox, SessionRefusesWhenOutboxIsFull) {
    SessionRig rig;
    Config c = rig.config("session_full");
    {
        Outbox pre(c.storage_dir + "/outbox");
        for (int i = 1; i <= 20; ++i) ASSERT_TRUE(pre.add(id_n(100 + i), "{}") == Outbox::AddResult::Added);
    }
    Session s(c, rig.deps());  // loads the 20 left by the earlier run
    EXPECT_EQ(s.outbox().size(), std::size_t{20});
    annotate(s);
    EXPECT_TRUE(s.submit() == SubmitResult::OutboxFull);
    EXPECT_EQ(s.annotations().size(), std::size_t{1});  // nothing lost
}

TEST(LiveReviewOutbox, StartupSendsOnce) {
    SessionRig rig;
    Config c = rig.config("session_startup");
    {
        Outbox pre(c.storage_dir + "/outbox");
        ASSERT_TRUE(pre.add(id_n(7), "{\"left\":true}") == Outbox::AddResult::Added);
    }
    Session s(c, rig.deps());
    s.tick(0.016f);
    ASSERT_EQ(rig.transport.requests.size(), std::size_t{1});
    EXPECT_EQ(rig.transport.requests[0].body, std::string("{\"left\":true}"));
}
