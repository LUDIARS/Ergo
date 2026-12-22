/// Labels with counts and the one-line messages of the session's results.
#include "ui_text.h"

namespace ergo::live_review::ui {

std::string auto_pause_label(bool on) { return std::string("修正で自動停止: ") + (on ? "ON" : "OFF"); }

std::string trial_label(std::size_t count) { return "試し置き " + std::to_string(count) + " 件"; }

std::string outbox_label(const SessionStatus& s) {
    std::string out = "未送信 " + std::to_string(s.outbox_queued + s.outbox_failed + s.outbox_needs_config) + " 件";
    if (s.outbox_failed > 0) out += " (失敗 " + std::to_string(s.outbox_failed) + ")";
    if (s.outbox_needs_config > 0) out += " (設定待ち " + std::to_string(s.outbox_needs_config) + ")";
    return out;
}

std::string submit_label(std::size_t annotations) {
    return std::string(text::kSubmit) + " (" + std::to_string(annotations) + ")";
}

std::string message_for(AddResult r) {
    switch (r) {
        case AddResult::Added: return {};
        case AddResult::Disabled: return "ライブレビューは無効です";
        case AddResult::NotInRedline: return "赤入れモードではありません";
        case AddResult::ShotLimit: return "ショットが上限 (8) です。先に提出してください";
        case AddResult::AnnotationLimit: return "指摘が上限 (64) です。先に提出してください";
        case AddResult::StrokeLimit: return text::kStrokeLimit;
        case AddResult::Empty: return "指摘にするものがありません";
    }
    return {};
}

std::string message_for(LayoutResult r) {
    switch (r) {
        case LayoutResult::Committed: return {};
        case LayoutResult::Restored: return "元の位置に戻しました";
        case LayoutResult::Refused: return "アプリが配置を断りました";
        case LayoutResult::NotEditable: return text::kNotEditable;
        case LayoutResult::OtherScene: return "この部品は別のシーンで動かしています";
        case LayoutResult::ShotLimit: return "ショットが上限 (8) です。先に提出してください";
        case LayoutResult::AnnotationLimit: return "指摘が上限 (64) です。先に提出してください";
        case LayoutResult::Disabled: return "ライブレビューは無効です";
        case LayoutResult::NotInRedline: return "赤入れモードではありません";
    }
    return {};
}

std::string message_for(SubmitResult r) {
    switch (r) {
        case SubmitResult::Queued: return "提出しました (送信中)";
        case SubmitResult::Disabled: return "ライブレビューは無効です";
        case SubmitResult::NoAnnotations: return "指摘がありません";
        case SubmitResult::NothingToSend: return "送れる指摘がありません (配置の送信は無効)";
        case SubmitResult::CapturePending: return "撮影中です。少し待ってから提出してください";
        case SubmitResult::OutboxFull: return "未送信が上限です。送信が済むまで提出できません";
        case SubmitResult::NotConfigured: return "送信先が設定されていません";
        case SubmitResult::StorageFailed: return "未送信の保管に書けませんでした";
    }
    return {};
}

} // namespace ergo::live_review::ui
