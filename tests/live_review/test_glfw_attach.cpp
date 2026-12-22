// attach_glfw's callback hand-over (§5.2) on a fake GLFW (no window, GLFW is not initialised): the window's
// callbacks are kept, input the live review uses does not reach them, the rest does, detaching puts them back.
#include <gtest/gtest.h>

#include <map>
#include <string>
#include <vector>

#include "glfw_router.h"

using namespace ergo::live_review;
using namespace ergo::live_review::detail;

namespace {

struct FakeWindowCallbacks {
    GLFWcursorposfun   cursor = nullptr;
    GLFWmousebuttonfun button = nullptr;
    GLFWscrollfun      scroll = nullptr;
    GLFWkeyfun         key    = nullptr;
    GLFWcharfun        chr    = nullptr;
};

std::map<GLFWwindow*, FakeWindowCallbacks>& windows() {
    static std::map<GLFWwindow*, FakeWindowCallbacks> w;
    return w;
}

template <class F>
F swap_in(F& slot, F next) {
    F prev = slot;
    slot   = next;
    return prev;
}

GlfwApi fake_api() {
    GlfwApi a;
    a.set_cursor_pos   = [](GLFWwindow* w, GLFWcursorposfun f) { return swap_in(windows()[w].cursor, f); };
    a.set_mouse_button = [](GLFWwindow* w, GLFWmousebuttonfun f) { return swap_in(windows()[w].button, f); };
    a.set_scroll       = [](GLFWwindow* w, GLFWscrollfun f) { return swap_in(windows()[w].scroll, f); };
    a.set_key          = [](GLFWwindow* w, GLFWkeyfun f) { return swap_in(windows()[w].key, f); };
    a.set_char         = [](GLFWwindow* w, GLFWcharfun f) { return swap_in(windows()[w].chr, f); };
    return a;
}

/// What the game's own callbacks received.
struct GameLog {
    int          cursor = 0, button = 0, scroll = 0, key = 0, chr = 0;
    unsigned int last_char = 0;
};
GameLog& game() {
    static GameLog g;
    return g;
}

void game_cursor(GLFWwindow*, double, double) { ++game().cursor; }
void game_button(GLFWwindow*, int, int, int) { ++game().button; }
void game_scroll(GLFWwindow*, double, double) { ++game().scroll; }
void game_key(GLFWwindow*, int, int, int, int) { ++game().key; }
void game_char(GLFWwindow*, unsigned int c) {
    ++game().chr;
    game().last_char = c;
}

/// A window id that is never dereferenced (GLFWwindow is opaque).
GLFWwindow* fake_window(int n) {
    static int ids[4];
    return reinterpret_cast<GLFWwindow*>(&ids[n]);
}

void install_game(GLFWwindow* w) {
    windows()[w] = FakeWindowCallbacks{game_cursor, game_button, game_scroll, game_key, game_char};
    game()       = GameLog{};
}

struct Review {
    bool                      take_all = false;  ///< redline mode: everything is used
    std::vector<PointerEvent> pointers;
    std::vector<KeyEvent>     keys;
    std::vector<std::string>  texts;

    ReviewInput input() {
        ReviewInput in;
        in.pointer = [this](const PointerEvent& e) {
            pointers.push_back(e);
            return take_all || (e.x < 100.0f && e.y < 50.0f);  // "the toolbar" is the top-left 100×50
        };
        in.key = [this](const KeyEvent& e) {
            keys.push_back(e);
            return take_all;
        };
        in.text = [this](std::string_view t) {
            texts.emplace_back(t);
            return take_all;
        };
        return in;
    }
};

} // namespace

TEST(GlfwAttach, KeepsAndRestoresTheWindowsCallbacks) {
    GLFWwindow* w = fake_window(0);
    install_game(w);
    Review r;
    {
        auto a = attach_glfw_with(w, r.input(), fake_api());
        ASSERT_TRUE(a != nullptr);
        EXPECT_TRUE(windows()[w].cursor != game_cursor);
        EXPECT_TRUE(windows()[w].key != game_key);
        EXPECT_TRUE(attach_glfw_with(w, r.input(), fake_api()) == nullptr);  // one attachment per window
    }
    EXPECT_TRUE(windows()[w].cursor == game_cursor);
    EXPECT_TRUE(windows()[w].button == game_button);
    EXPECT_TRUE(windows()[w].scroll == game_scroll);
    EXPECT_TRUE(windows()[w].key == game_key);
    EXPECT_TRUE(windows()[w].chr == game_char);
    EXPECT_TRUE(attach_glfw_with(nullptr, r.input(), fake_api()) == nullptr);
}

TEST(GlfwAttach, UnusedInputReachesTheGameAndUsedInputDoesNot) {
    GLFWwindow* w = fake_window(1);
    install_game(w);
    Review r;
    auto   a = attach_glfw_with(w, r.input(), fake_api());
    ASSERT_TRUE(a != nullptr);
    auto& cb = windows()[w];

    cb.cursor(w, 400.0, 300.0);  // not on the toolbar: the game gets it
    cb.button(w, GLFW_MOUSE_BUTTON_LEFT, GLFW_PRESS, 0);
    cb.button(w, GLFW_MOUSE_BUTTON_LEFT, GLFW_RELEASE, 0);
    EXPECT_EQ(game().cursor, 1);
    EXPECT_EQ(game().button, 2);

    cb.cursor(w, 10.0, 10.0);  // on the toolbar: the live review keeps it
    cb.button(w, GLFW_MOUSE_BUTTON_LEFT, GLFW_PRESS, GLFW_MOD_SHIFT);
    cb.scroll(w, 0.0, 1.0);
    EXPECT_EQ(game().cursor, 1);
    EXPECT_EQ(game().button, 2);
    EXPECT_EQ(game().scroll, 0);
    ASSERT_FALSE(r.pointers.empty());
    EXPECT_EQ(r.pointers.back().phase, PointerPhase::Wheel);
    EXPECT_FLOAT_EQ(r.pointers.back().wheel_y, 1.0f);
    EXPECT_EQ(r.pointers[r.pointers.size() - 2].button, PointerButton::Primary);
    EXPECT_EQ(r.pointers[r.pointers.size() - 2].modifiers, kModShift);

    cb.key(w, GLFW_KEY_ESCAPE, 1, GLFW_PRESS, 0);  // keys are not used in normal mode
    cb.chr(w, 0x3042);                              // あ
    EXPECT_EQ(game().key, 1);
    EXPECT_EQ(game().chr, 1);
    EXPECT_EQ(game().last_char, 0x3042u);
    ASSERT_FALSE(r.keys.empty());
    EXPECT_EQ(r.keys.back().key, Key::Escape);
    ASSERT_FALSE(r.texts.empty());
    EXPECT_EQ(r.texts.back(), "\xE3\x81\x82");
}

TEST(GlfwAttach, RedlineModeLetsNothingThrough) {
    GLFWwindow* w = fake_window(2);
    install_game(w);
    Review r;
    r.take_all = true;
    auto a     = attach_glfw_with(w, r.input(), fake_api());
    ASSERT_TRUE(a != nullptr);
    auto& cb = windows()[w];
    cb.cursor(w, 400.0, 300.0);
    cb.button(w, GLFW_MOUSE_BUTTON_RIGHT, GLFW_PRESS, 0);
    cb.button(w, GLFW_MOUSE_BUTTON_RIGHT, GLFW_RELEASE, 0);
    cb.scroll(w, 0.0, -2.0);
    cb.key(w, GLFW_KEY_W, 17, GLFW_PRESS, 0);  // a key the UI does not know is still taken
    cb.key(w, GLFW_KEY_W, 17, GLFW_RELEASE, 0);
    cb.chr(w, 'w');
    EXPECT_EQ(game().cursor + game().button + game().scroll + game().key + game().chr, 0);
    EXPECT_EQ(r.keys.front().key, Key::None);
    EXPECT_FALSE(r.keys.back().pressed);
}

TEST(GlfwAttach, PointerTransformAndDetach) {
    GLFWwindow* w = fake_window(3);
    install_game(w);
    Review r;
    auto   a = attach_glfw_with(w, r.input(), fake_api());
    ASSERT_TRUE(a != nullptr);
    a->set_pointer_transform(0.5f, 20.0f, 10.0f);
    windows()[w].cursor(w, 220.0, 110.0);
    ASSERT_EQ(r.pointers.size(), 1u);
    EXPECT_FLOAT_EQ(r.pointers[0].x, 100.0f);
    EXPECT_FLOAT_EQ(r.pointers[0].y, 50.0f);
    a->detach();
    EXPECT_FALSE(a->attached());
    windows()[w].cursor(w, 1.0, 1.0);  // the game's own callback again
    EXPECT_EQ(game().cursor, 2);       // the first (not on the toolbar) and this one
    EXPECT_EQ(r.pointers.size(), 1u);
}

TEST(GlfwAttach, Translation) {
    EXPECT_EQ(glfw_key(GLFW_KEY_ENTER), Key::Enter);
    EXPECT_EQ(glfw_key(GLFW_KEY_KP_ENTER), Key::Enter);
    EXPECT_EQ(glfw_key(GLFW_KEY_A), Key::A);
    EXPECT_EQ(glfw_key(GLFW_KEY_F5), Key::None);
    EXPECT_EQ(glfw_mods(GLFW_MOD_SHIFT | GLFW_MOD_CONTROL), kModShift | kModControl);
    EXPECT_EQ(glfw_button(GLFW_MOUSE_BUTTON_MIDDLE), PointerButton::Middle);
    EXPECT_EQ(utf8_of(0x1F600), "\xF0\x9F\x98\x80");
    EXPECT_EQ(utf8_of(0xD800), "");
}
