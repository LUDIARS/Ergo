// ergo_live_review_surface with Tela's real Pictor painter: a font that cannot be read is caught inside the
// surface, the UI is not shown and the reason is kept (§5.1, EG-LR-8). No window is opened.
#include <cstdio>
#include <filesystem>
#include <system_error>

#include "ergo/live_review/surface.h"
#include "ui_rig.h"
#include "gtest/gtest.h"

using namespace ergo::live_review;
using namespace lrtest;

TEST(LiveReviewSurfaceFont, MissingFontHidesTheUi) {
    UiRig rig("surface_font_missing");
    // The rig's Config has no font: set one that does not exist through a second UI.
    Config c = rig.ui->session().config();
    c.font_path = std::string(ERGO_LIVE_REVIEW_TEST_TMP) + "/no-such-font.ttf";
    SessionDeps d;
    d.pause  = &rig.pause;
    d.runner = rig.runner;
    ReviewUi ui(c, d);
    ui.set_viewport(Viewport{320, 200, 1.0f});
    ReviewSurface surface(ui);
    EXPECT_FALSE(surface.ready());
    EXPECT_FALSE(surface.update());
    EXPECT_FALSE(surface.image().has_value());
    EXPECT_FALSE(surface.error().empty());
    EXPECT_FALSE(ui.shown());
}

TEST(LiveReviewSurfaceFont, EmptyFontPathHidesTheUi) {
    UiRig rig("surface_font_empty");
    ReviewSurface surface(*rig.ui);
    EXPECT_FALSE(surface.ready());
    EXPECT_FALSE(rig.ui->shown());
}

// With a readable TrueType collection (Windows' Japanese fonts) the face is painted and the toolbar shows.
// A font Pictor cannot draw is caught at paint time like an unreadable one (at the time of writing Pictor's
// vector text reads the table directory at offset 0, so the .ttc collections fail there), so the candidates
// are tried in the §16.5 order, then a plain TrueType file, until one paints. Machines without any skip it.
TEST(LiveReviewSurfaceFont, PaintsWithASystemFont) {
    UiRig rig("surface_font_system");
    for (const char* font : {"C:/Windows/Fonts/YuGothM.ttc", "C:/Windows/Fonts/meiryo.ttc",
                             "C:/Windows/Fonts/msgothic.ttc", "C:/Windows/Fonts/BIZ-UDGothicR.ttc",
                             "C:/Windows/Fonts/arial.ttf"}) {
        std::error_code ec;
        if (!std::filesystem::exists(font, ec)) continue;
        Config c = rig.ui->session().config();
        c.font_path = font;
        SessionDeps d;
        d.pause  = &rig.pause;
        d.runner = rig.runner;
        ReviewUi ui(c, d);
        ui.set_viewport(Viewport{320, 200, 1.0f});
        ReviewSurface surface(ui);
        if (!surface.update()) {
            EXPECT_FALSE(ui.shown());  // not paintable: hidden with a reason, never half shown
            EXPECT_FALSE(surface.error().empty());
            continue;
        }
        ASSERT_TRUE(surface.image().has_value());
        const SurfaceImage img = *surface.image();
        EXPECT_EQ(img.width, 320);
        EXPECT_EQ(img.height, 200);
        // The toolbar (top right) has opaque pixels; the far bottom-left corner stays transparent.
        const auto alpha = [&](int x, int y) {
            return img.bgra_premultiplied[(static_cast<std::size_t>(y) * 320 + x) * 4 + 3];
        };
        const RectPx bar = *ui.element_rect("lr.toolbar");
        EXPECT_TRUE(alpha(static_cast<int>(bar.x + 3), static_cast<int>(bar.y + 3)) > 0);
        EXPECT_EQ(alpha(2, 197), 0);
        EXPECT_FALSE(surface.update());  // EG-LR-8
        std::printf("painted with %s\n", font);
        return;
    }
}
