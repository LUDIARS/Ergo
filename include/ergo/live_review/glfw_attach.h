#pragma once
/// ergo_live_review_overlay: hooks a ReviewUi in front of a GLFW window's input (§5.2).
///
/// attach_glfw keeps the callbacks the window already has (cursor position, mouse button, scroll, key, char),
/// puts its own in their place, and calls the kept one only for input the live review did not use
/// (ReviewUi::on_* returned false). In redline mode the live review uses everything, so nothing reaches the
/// game (EG-LR-4). Window callbacks (close, size, focus, …) are left alone. Main thread only, one attachment
/// per window. Destroying the attachment puts the kept callbacks back.

#include <memory>

struct GLFWwindow;

namespace ergo::live_review {

class ReviewUi;

class GlfwAttachment {
public:
    struct Impl;
    explicit GlfwAttachment(std::unique_ptr<Impl> impl);
    ~GlfwAttachment();

    GlfwAttachment(const GlfwAttachment&)            = delete;
    GlfwAttachment& operator=(const GlfwAttachment&) = delete;

    /// Cursor position (GLFW screen coordinates) → viewport logical px: (pos - offset) × scale. Default 1, 0.
    /// For a window whose framebuffer is larger than its screen size: scale = framebuffer / window / dpi_scale.
    void set_pointer_transform(float scale, float offset_x = 0.0f, float offset_y = 0.0f);
    /// Puts the kept callbacks back (also done by the destructor).
    void detach();
    bool attached() const;

private:
    std::unique_ptr<Impl> impl_;
};

/// Null when `window` is null or already attached.
std::unique_ptr<GlfwAttachment> attach_glfw(GLFWwindow* window, ReviewUi& ui);

} // namespace ergo::live_review
