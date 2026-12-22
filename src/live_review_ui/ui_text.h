#pragma once
/// The UI's words (§6.1, §6.2, §5.5) and the one-line messages for the session's results.

#include <string>

#include "ergo/live_review/session.h"

namespace ergo::live_review::ui {

namespace text {
inline constexpr const char* kNoInputGate   = "このアプリは機器の入力を止められません";
inline constexpr const char* kPause         = "停止";
inline constexpr const char* kPlay          = "再生";
inline constexpr const char* kCannotPause   = "停止できません";
inline constexpr const char* kPausedOthers  = "停止中 (他の要求)";
inline constexpr const char* kPaused        = "停止中";
inline constexpr const char* kRunning       = "再生中";
inline constexpr const char* kRedline       = "修正";
inline constexpr const char* kJump          = "ジャンプ";
inline constexpr const char* kNoJump        = "ジャンプ先なし";
inline constexpr const char* kRetry         = "再送";
inline constexpr const char* kRevertAll     = "全部元に戻す";
inline constexpr const char* kSelect        = "選択";
inline constexpr const char* kPen           = "赤ペン";
inline constexpr const char* kEraser        = "消しゴム";
inline constexpr const char* kLayout        = "配置";
inline constexpr const char* kSubmit        = "修正を提出";
inline constexpr const char* kCapturing     = "撮影中";
inline constexpr const char* kExit          = "終了";
inline constexpr const char* kDiscard       = "破棄";
inline constexpr const char* kDiscardYes    = "本当に破棄";
inline constexpr const char* kDiscardNo     = "やめる";
inline constexpr const char* kNoteOk        = "確定";
inline constexpr const char* kNoteCancel    = "取消";
inline constexpr const char* kNotePlaceholder = "注釈 (空でも確定できます)";
inline constexpr const char* kNoBoundary    = "ここに境界はありません。ドラッグで範囲を選べます";
inline constexpr const char* kNotEditable   = "この部品は動かせません";
inline constexpr const char* kStrokeLimit   = "線の上限です。注釈を確定するか提出してください";
inline constexpr const char* kCollapse      = "－";
inline constexpr const char* kExpand        = "＋";
}

std::string auto_pause_label(bool on);
std::string trial_label(std::size_t count);
std::string outbox_label(const SessionStatus& status);
std::string submit_label(std::size_t annotations);

std::string message_for(AddResult result);
std::string message_for(LayoutResult result);
std::string message_for(SubmitResult result);

} // namespace ergo::live_review::ui
