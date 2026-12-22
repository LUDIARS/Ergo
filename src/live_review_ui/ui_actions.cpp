/// ReviewUi: toolbar actions (§6.1, §6.2) and the note editor of each annotation.
#include <string>
#include <utility>

#include "review_ui_impl.h"
#include "ui_text.h"

namespace ergo::live_review {

namespace {

bool starts_with(const std::string& s, const char* prefix) { return s.rfind(prefix, 0) == 0; }

std::uint32_t serial_after(const std::string& id, const char* prefix) {
    const std::string digits = id.substr(std::string(prefix).size());
    std::uint32_t value = 0;
    for (const char c : digits) {
        if (c < '0' || c > '9') return 0;
        value = value * 10u + static_cast<std::uint32_t>(c - '0');
    }
    return value;
}

} // namespace

void ReviewUi::Impl::run_actions() {
    // Callbacks only queue ids: an action may redeclare the document Tela is iterating.
    while (!actions.empty()) {
        std::vector<std::string> queued;
        queued.swap(actions);
        for (const std::string& id : queued) run_action(id);
    }
}

void ReviewUi::Impl::run_action(const std::string& id) {
    Session& s = *session;
    const SessionStatus st = s.status();
    if (id == "lr.collapse") {
        collapsed = !collapsed;
    } else if (id == "lr.pause") {
        if (!s.set_user_paused(!st.paused_by_user)) message = ui::text::kCannotPause;
    } else if (id == "lr.redline") {
        s.enter_redline();
        reset_tools();
        tool    = Tool::Select;
        message.clear();
    } else if (id == "lr.jump") {
        jump_open = !jump_open;
    } else if (starts_with(id, "lr.jump.item.")) {
        const std::uint32_t index = serial_after(id, "lr.jump.item.");
        const auto targets = s.jump_targets();
        if (index < targets.size()) {
            message = s.jump(targets[index].id) ? std::string() : "ジャンプできませんでした: " + targets[index].label;
        }
        jump_open = false;
    } else if (id == "lr.retry") {
        s.retry_outbox();
    } else if (id == "lr.autopause") {
        s.set_auto_pause(!st.auto_pause);
    } else if (id == "lr.revert_all") {
        s.revert_all_layouts();
        layout_target.reset();
    } else if (id == "lr.tool.select") {
        change_tool(Tool::Select);
    } else if (id == "lr.tool.pen") {
        change_tool(Tool::Pen);
    } else if (id == "lr.tool.eraser") {
        change_tool(Tool::Eraser);
    } else if (id == "lr.tool.layout") {
        change_tool(Tool::Layout);
    } else if (id == "lr.submit") {
        commit_pending();
        const SubmitResult r = s.submit();
        message = ui::message_for(r);
        if (r == SubmitResult::Queued) {
            close_note();
            reset_tools();
        }
    } else if (id == "lr.exit") {
        leave_redline();
    } else if (id == "lr.discard") {
        confirm_discard = true;
    } else if (id == "lr.discard.yes") {
        close_note();
        s.cancel_pen();
        s.discard();
        reset_tools();
        message.clear();
    } else if (id == "lr.discard.no") {
        confirm_discard = false;
    } else if (starts_with(id, "lr.list.del.")) {
        const std::uint32_t serial = serial_after(id, "lr.list.del.");
        if (note_kind == NoteKind::Edit && note_serial == serial) close_note();
        s.remove_annotation(serial);
    } else if (starts_with(id, "lr.list.")) {
        const std::uint32_t serial = serial_after(id, "lr.list.");
        commit_pending();
        open_note(NoteKind::Edit, serial);
    } else if (id == "lr.note.ok") {
        commit_note();
    } else if (id == "lr.note.cancel") {
        cancel_note();
    }
}

void ReviewUi::Impl::open_note(NoteKind kind, std::uint32_t serial) {
    note_kind   = kind;
    note_serial = serial;
    note_text.clear();
    if (kind == NoteKind::Edit) {
        for (const Annotation& a : session->annotations()) {
            if (a.serial == serial) note_text = a.note;
        }
    }
    focus_note = true;
    blink      = 0.0f;
}

void ReviewUi::Impl::commit_note() {
    switch (note_kind) {
        case NoteKind::None: return;
        case NoteKind::Select:
            if (select) {
                const AddResult r = session->add_select(select->rect(), select->target(), note_text);
                message = ui::message_for(r);
            }
            break;
        case NoteKind::Pen: message = ui::message_for(session->commit_pen(note_text)); break;
        case NoteKind::Edit: session->set_note(note_serial, note_text); break;
    }
    close_note();
}

void ReviewUi::Impl::cancel_note() {
    if (note_kind == NoteKind::Pen) session->cancel_pen();
    close_note();
}

void ReviewUi::Impl::close_note() {
    note_kind   = NoteKind::None;
    note_serial = 0;
    note_text.clear();
    select.reset();
    focus_note = false;
    if (runtime.focused() == "lr.note.field") runtime.blur();
}

void ReviewUi::Impl::commit_pending() {
    // A selection or pen group waiting for its note becomes an annotation with the note typed so far.
    if (note_kind == NoteKind::Select || note_kind == NoteKind::Pen || note_kind == NoteKind::Edit) commit_note();
}

void ReviewUi::Impl::change_tool(Tool next) {
    if (next == Tool::Layout && deps.layout == nullptr) return;
    if (next == tool) return;
    commit_pending();
    reset_tools();
    tool = next;
}

void ReviewUi::Impl::leave_redline() {
    commit_pending();  // EG-LR-6: what was made stays
    session->exit_redline();
    reset_tools();
    jump_open = false;
}

} // namespace ergo::live_review
