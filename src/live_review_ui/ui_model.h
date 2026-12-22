#pragma once
/// What the review UI shows, as plain values (no Tela type). ReviewUi builds it from the session and its own
/// state and redeclares the Tela document only when it differs from the last one (EG-LR-8).

#include <cstdint>
#include <string>
#include <vector>

#include "ergo/live_review/types.h"

namespace ergo::live_review::ui {

struct Rgba {
    std::uint8_t r = 0;
    std::uint8_t g = 0;
    std::uint8_t b = 0;
    std::uint8_t a = 255;
    bool operator==(const Rgba& o) const { return r == o.r && g == o.g && b == o.b && a == o.a; }
};

/// One drawn shape of the marks layer, viewport px.
struct Shape {
    enum class Kind { Frame, DashedFrame, Polyline, Line, Badge, Handle, Fill };
    Kind                 kind  = Kind::Frame;
    RectPx               rect;    ///< Frame / DashedFrame / Badge / Handle / Fill
    std::vector<PointPx> points;  ///< Polyline / Line (2 points)
    Rgba                 color;
    float                width = 2.0f;
    bool operator==(const Shape& o) const;
};

/// A number drawn over a badge.
struct NumberLabel {
    int   number = 0;
    float x      = 0.0f;
    float y      = 0.0f;
    bool operator==(const NumberLabel& o) const { return number == o.number && x == o.x && y == o.y; }
};

/// One control of a toolbar row.
struct Item {
    enum class Kind { Button, Text, Status, ListItem };
    Kind        kind = Kind::Text;
    std::string id;
    std::string label;
    std::string detail;    ///< ListItem
    bool        selected = false;
    int         tone     = 0;  ///< Status: 0 neutral, 1 good, 2 warning, 3 bad
    float       weight   = 1.0f;  ///< share of the row width
    bool operator==(const Item& o) const;
};

using Row = std::vector<Item>;

struct NoteEditor {
    bool        open = false;
    float       x    = 0.0f;
    float       y    = 0.0f;
    std::string title;
    std::string text;
    bool operator==(const NoteEditor& o) const {
        return open == o.open && x == o.x && y == o.y && title == o.title && text == o.text;
    }
};

struct Model {
    bool                     shown = false;
    float                    width = 0.0f;   ///< viewport, logical px
    float                    height = 0.0f;
    float                    toolbar_x = 0.0f;
    float                    toolbar_y = 0.0f;
    float                    toolbar_w = 0.0f;
    std::vector<Row>         rows;
    std::vector<Shape>       shapes;
    std::vector<NumberLabel> numbers;
    NoteEditor               note;
    bool operator==(const Model& o) const;
    bool operator!=(const Model& o) const { return !(*this == o); }
};

} // namespace ergo::live_review::ui
