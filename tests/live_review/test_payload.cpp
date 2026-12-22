// pf-live-review/1 body: golden files (§7, §17.3) and the per-field rules.
#ifndef ERGO_LIVE_REVIEW_TEST_DATA
#define ERGO_LIVE_REVIEW_TEST_DATA "tests/live_review/data"
#endif
#ifndef ERGO_LIVE_REVIEW_TEST_TMP
#define ERGO_LIVE_REVIEW_TEST_TMP "live_review_test_tmp"
#endif

#include <cstdio>
#include <string>

#include "ergo/common/json_min.h"
#include "ergo/io/file.h"
#include "ergo/live_review/payload.h"
#include "gtest/gtest.h"

using namespace ergo::live_review;

namespace {

std::string golden(const char* name) {
    std::string text;
    ergo::io::read_file(std::string(ERGO_LIVE_REVIEW_TEST_DATA) + "/" + name, text);
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) text.pop_back();
    return text;
}

bool same_as_golden(const std::string& body, const char* name) {
    const std::string expected = golden(name);
    if (body == expected) return true;
    std::printf("  golden %s differs. actual:\n%s\n", name, body.c_str());
    return false;
}

Shot shot(std::uint32_t serial, bool paused) {
    Shot s;
    s.serial     = serial;
    s.scene      = SceneRef{"01JHOME", "f1", "ホーム"};
    s.viewport   = Viewport{1920, 1080, 1.0f};
    s.frame      = 12345;
    s.world_time = 12.34;
    s.paused     = paused;
    return s;
}

Submission base() {
    Submission sub;
    sub.client_submission_id = "0b6f1d2e-3c4b-4a5d-8e6f-7a8b9c0d1e2f";
    sub.created_at           = "2026-12-22T05:00:00.000Z";
    sub.app                  = AppInfo{"AdventureCube", "1.4.0+abc123", "windows", "ergo"};
    return sub;
}

} // namespace

TEST(LiveReviewPayload, GoldenSelectAndPen) {
    Submission sub = base();
    Shot s1 = shot(7, true);
    s1.image = ShotImage{"image/jpeg", Bytes{0xFF, 0xD8, 0xFF, 0xE0}};
    sub.shots.push_back(s1);
    sub.shots.push_back(shot(9, false));  // no annotation refers to it: left out

    Annotation select;
    select.shot   = 7;
    select.kind   = AnnotationKind::Select;
    select.note   = "HP バーをもう少し左へ";
    select.rect   = NormRect{120, 80, 2400, 300};
    select.target = TargetRef{"ui", "hud/hp_bar", "hud/hp_bar", "HP Bar", "{}"};
    sub.annotations.push_back(select);

    Annotation pen;
    pen.shot    = 7;
    pen.kind    = AnnotationKind::Pen;
    pen.note    = "ここの余白を詰める";
    pen.strokes = {{100, 200, 180, 260, 300, 240}};
    sub.annotations.push_back(pen);

    Annotation free_rect;
    free_rect.shot = 7;
    free_rect.kind = AnnotationKind::Select;
    free_rect.rect = NormRect{0, 0, 10000, 10000};
    sub.annotations.push_back(free_rect);

    EXPECT_TRUE(same_as_golden(build_payload(sub), "payload_select_pen.golden.json"));
}

TEST(LiveReviewPayload, GoldenLayoutWithHost) {
    Submission sub = base();
    sub.shots.push_back(shot(3, true));
    Annotation layout;
    layout.shot    = 3;
    layout.kind    = AnnotationKind::Layout;
    layout.note    = "HP バーを左上へ寄せる";
    layout.target  = TargetRef{"ui", "hud/hp_bar", "hud/hp_bar", "HP Bar", "{\"pfId\":\"el_01J\"}"};
    layout.rect    = NormRect{120, 80, 2400, 300};
    layout.to_rect = NormRect{60, 60, 2400, 300};
    HostLayout host;
    host.unit = "px";
    host.from = HostRect{"px", 23, 9, 461, 32};
    host.to   = HostRect{"px", 12, 6, 461, 32};
    layout.host = host;
    sub.annotations.push_back(layout);

    EXPECT_TRUE(same_as_golden(build_payload(sub), "payload_layout.golden.json"));
}

TEST(LiveReviewPayload, TextLimitsAndAttrs) {
    Submission sub = base();
    sub.shots.push_back(shot(1, false));
    Annotation a;
    a.shot = 1;
    a.kind = AnnotationKind::Select;
    a.rect = NormRect{1, 2, 3, 4};
    a.note = std::string("a\x01" "b\nc\t") + std::string(3000, 'x');
    a.target = TargetRef{"ui", std::string(600, 'i'), "p", "l", "[1,2]"};  // attrs not an object
    sub.annotations.push_back(a);

    const std::string body = build_payload(sub);
    ergo::common::jsonm::JsonValue v;
    ASSERT_TRUE(ergo::common::jsonm::parse(body, v));
    const auto& ann  = (*v.find("annotations")->a)[0];
    const std::string note = ann.find("note")->s;
    EXPECT_EQ(note.size(), std::size_t{2000});
    EXPECT_EQ(note.substr(0, 4), std::string("ab\nc"));  // control characters other than \n removed
    EXPECT_EQ(ann.find("target")->find("id")->s.size(), std::size_t{512});
    EXPECT_TRUE(ann.find("target")->find("attrs")->is_object());
    EXPECT_EQ(ann.find("shotId")->s, std::string("s1"));
}

TEST(LiveReviewPayload, SameInputSameBytes) {
    Submission sub = base();
    sub.shots.push_back(shot(1, false));
    Annotation a;
    a.shot = 1;
    a.rect = NormRect{1, 2, 3, 4};
    sub.annotations.push_back(a);
    EXPECT_EQ(build_payload(sub), build_payload(sub));
}

TEST(LiveReviewPayload, PlatformIsLowerCase) {
    const std::string p = current_platform();
    EXPECT_FALSE(p.empty());
    for (const char c : p) EXPECT_TRUE(c >= 'a' && c <= 'z');
}
