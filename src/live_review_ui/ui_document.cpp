/// ReviewUi: the model as one Tela declaration (marks canvases, numbers, toolbar, note editor).
#include <string>
#include <utility>

#include <tela/document.hpp>

#include "review_ui_impl.h"
#include "tela_drawings.h"
#include "ui_text.h"

namespace ergo::live_review {

namespace {

constexpr float kPadding = 8.0f;
constexpr float kGap     = 6.0f;
constexpr float kBadge   = 18.0f;

::tela::Layout positioned(float x, float y, float width, float height = 0.0f) {
    ::tela::Layout l;
    l.positioned = true;
    l.x          = x;
    l.y          = y;
    l.width      = width;
    l.height     = height;
    return l;
}

::tela::Layout sized(float width) {
    ::tela::Layout l;
    l.width = width;
    return l;
}

::tela::Tone tone_of(int t) {
    switch (t) {
        case 1: return ::tela::Tone::good;
        case 2: return ::tela::Tone::warning;
        case 3: return ::tela::Tone::bad;
        default: return ::tela::Tone::neutral;
    }
}

} // namespace

void ReviewUi::Impl::declare(const ui::Model& m) {
    ::tela::Document doc;
    if (!m.shown) {
        runtime.document(std::move(doc));
        return;
    }
    // Marks first: everything declared later is drawn over them.
    const auto drawings = ui::to_drawings(m.shapes);
    for (std::size_t i = 0; i < drawings.size(); ++i) {
        ::tela::Layout l = positioned(0.0f, 0.0f, m.width, m.height);
        l.padding = 0.0f;
        doc.canvas("lr.marks." + std::to_string(i), drawings[i], l);
    }
    for (std::size_t i = 0; i < m.numbers.size(); ++i) {
        const ui::NumberLabel& n = m.numbers[i];
        ::tela::Layout l = positioned(n.x - kBadge * 0.5f, n.y - kBadge * 0.5f, kBadge);
        l.padding    = 1.0f;
        l.text_scale = 0.7f;
        doc.text("lr.num." + std::to_string(i), std::to_string(n.number), l);
    }

    const float inner = m.toolbar_w - 2.0f * kPadding;
    doc.panel("lr.toolbar", [&] {
        for (std::size_t r = 0; r < m.rows.size(); ++r) {
            const ui::Row& row = m.rows[r];
            float total = 0.0f;
            for (const ui::Item& item : row) total += item.weight;
            const float free = inner - kGap * static_cast<float>(row.size() > 0 ? row.size() - 1 : 0);
            ::tela::Layout rl;
            rl.flow    = ::tela::Flow::row;
            rl.padding = 0.0f;
            rl.gap     = kGap;
            doc.panel("lr.row." + std::to_string(r), [&] {
                for (const ui::Item& item : row) {
                    const float w = total > 0.0f ? free * item.weight / total : free;
                    const std::string id = item.id;
                    switch (item.kind) {
                        case ui::Item::Kind::Button:
                            doc.button(id, item.label, [this, id] { actions.push_back(id); }, sized(w));
                            break;
                        case ui::Item::Kind::Text: doc.text(id, item.label, sized(w)); break;
                        case ui::Item::Kind::Status: doc.status(id, item.label, tone_of(item.tone), sized(w)); break;
                        case ui::Item::Kind::ListItem:
                            doc.list_item(id, item.label, item.detail, item.selected, [this, id] { actions.push_back(id); },
                                          sized(w));
                            break;
                    }
                }
            }, rl);
        }
    }, positioned(m.toolbar_x, m.toolbar_y, m.toolbar_w));

    if (m.note.open) {
        doc.panel("lr.note", [&] {
            const float w = 260.0f - 2.0f * kPadding;
            doc.text("lr.note.title", m.note.title, sized(w));
            ::tela::TextFieldOptions options;
            options.placeholder = ui::text::kNotePlaceholder;
            options.on_change   = [this](const std::string& value) { note_text = value; };
            options.on_submit   = [this] { actions.push_back("lr.note.ok"); };
            doc.text_field("lr.note.field", m.note.text, std::move(options), sized(w));
            ::tela::Layout rl;
            rl.flow    = ::tela::Flow::row;
            rl.padding = 0.0f;
            rl.gap     = kGap;
            const float bw = (w - kGap) * 0.5f;
            doc.panel("lr.note.row", [&] {
                doc.button("lr.note.ok", ui::text::kNoteOk, [this] { actions.push_back("lr.note.ok"); }, sized(bw));
                doc.button("lr.note.cancel", ui::text::kNoteCancel, [this] { actions.push_back("lr.note.cancel"); }, sized(bw));
            }, rl);
        }, positioned(m.note.x, m.note.y, 260.0f));
    }
    runtime.document(std::move(doc));
}

} // namespace ergo::live_review
