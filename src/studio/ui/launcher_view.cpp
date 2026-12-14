#include "ergo/studio/ui/launcher_view.h"

#include "ergo/studio/project/intake.h"
#include "ergo/studio/project/project_plugins.h"

#include <filesystem>

#include <utility>

namespace ergo::studio::ui {

namespace {

/// Runs `op` (which may set `err`), records the failure for the next build, then `changed`.
struct Operation {
    LauncherInput*                    input;
    std::function<void()>             changed;
    std::function<bool(std::string&)> op;

    void operator()() const {
        std::string err;
        input->error = op(err) ? std::string() : err;
        if (changed) changed();
    }
};

ClickFn operation(LauncherInput& input, const std::function<void()>& changed, std::function<bool(std::string&)> op) {
    return ClickFn(Operation{&input, changed, std::move(op)});
}

/// The window's line about the remote dev server: stopped, or what it serves and where.
void build_server_status(ViewBuilder& b, const project::DevServerStatus& s) {
    if (!s.running) {
        b.muted("リモート開発サーバは停止中です。プロジェクトの「リモート開発サーバ起動」で始めます。");
        return;
    }
    ViewBuilder p = b.panel(4);
    p.label("リモート開発サーバ稼働中", &p.theme().ok);
    p.muted("手元: " + s.local_url);
    if (s.remote_target.empty()) {
        p.muted("遠隔: 無効 (ERGO_STUDIO_REMOTE_PORT で有効にします)");
        return;
    }
    p.muted("遠隔: " + s.remote_target + " (cloudflared / tailscale serve の転送先)");
    for (const std::string& url : s.remote_urls) p.muted("    " + url);
}

/// The window's buttons of a row: start the remote dev server, or stop it.
void build_server_actions(ViewBuilder& actions, project::IDevServerControl& devserver, LauncherInput& input,
                          const std::function<void()>& changed, const project::LauncherRow& row,
                          const project::DevServerStatus& status) {
    const std::string source = row.source;
    if (status.running && status.source == row.source) {
        actions.name_next("devserver-stop");
        actions.button("停止", operation(input, changed, [&devserver](std::string&) {
                           devserver.stop();
                           return true;
                       }));
        return;
    }
    actions.name_next("devserver");
    if (row.missing) {
        actions.button("リモート開発サーバ起動", {});   // nothing to serve: shown, not usable
        return;
    }
    actions.button("リモート開発サーバ起動", operation(input, changed, [&devserver, source](std::string& err) {
                       return devserver.start(source, err);   // another project being served is stopped first
                   }), true);
}

const char* state_text(project::IntakeState state) {
    switch (state) {
    case project::IntakeState::present:        return "ある";
    case project::IntakeState::creatable:      return "作れる";
    case project::IntakeState::missing:        return "足りない";
    case project::IntakeState::not_applicable: return "この様式では不要";
    case project::IntakeState::elsewhere:      return "他のサービス";
    }
    return "";
}

/// The row's intake: its domain's checks against the files under its root.
void build_intake(ViewBuilder& p, const project::Launcher& launcher, LauncherInput& input, const LauncherScreen& screen,
                  const std::function<void()>& changed, const project::LauncherRow& row) {
    const project::ProjectPlugins* plugins = launcher.plugins();
    ViewBuilder box = p.panel(4);
    box.label("インテーク", nullptr, box.theme().title_size);
    if (row.domain.empty()) {
        box.muted("用途 (domain) が未設定なので点検する項目がありません。プロフィールに \"domain\" を書きます。");
        return;
    }
    std::vector<std::string> errors;
    const auto checks = project::intake_checks(plugins->domains(), row.domain, errors);
    const project::DiskProbe probe(std::filesystem::u8path(row.root));
    const project::IntakeProject project{row.name, row.style};
    const auto items = project::inspect_intake(checks, probe, project);
    if (items.empty()) box.muted("用途「" + row.domain + "」に点検する項目はありません。");
    size_t creatable = 0;
    for (const auto& item : items) {
        const ui_kit::Color* tone = nullptr;
        if (item.state == project::IntakeState::present) tone = &box.theme().ok;
        else if (item.state == project::IntakeState::missing) tone = &box.theme().warn;
        else if (item.state == project::IntakeState::creatable) tone = &box.theme().accent;
        if (item.state == project::IntakeState::creatable) ++creatable;
        ViewBuilder line = box.row(8);
        line.label(item.check.title);
        line.label(state_text(item.state), tone);
        if (!item.found.empty()) line.muted(item.found);
        else if (!item.check.how.empty() && item.state != project::IntakeState::not_applicable) line.muted(item.check.how);
    }
    for (const auto& e : errors) box.label(e, &box.theme().warn);
    if (row.open && plugins != nullptr) {
        const auto missing = plugins->plan().missing;
        const auto current = launcher.project().current();
        for (const auto& id : missing) {
            std::string source;
            if (current) {
                const auto it = current->plugin_sources.find(id);
                if (it != current->plugin_sources.end()) source = it->second;
            }
            box.label("未導入のプラグイン: " + id, &box.theme().warn);
            box.muted(source.empty() ? "    取得元がプロフィールにありません (手で導入します)"
                                     : "    取得元 " + source + " (Studio タブの「プラグイン」で導入します)");
        }
    }
    if (!input.intake_result.empty()) box.label(input.intake_result, &box.theme().ok);
    if (creatable == 0 || !screen.local) return;
    ViewBuilder actions = box.row(8);
    actions.name_next("intake-preview");
    actions.button(input.intake_preview ? "作るファイルを隠す" : "作るファイルを見る", [&input, changed] {
        input.intake_preview = !input.intake_preview;
        if (changed) changed();
    });
    const std::string root = row.root;
    actions.name_next("intake-create");
    actions.button("足りない分を作る", operation(input, changed, [&input, items, root, project](std::string& err) {
                       std::vector<std::string> problems;
                       const project::DiskProbe disk(std::filesystem::u8path(root));
                       const auto files = project::intake_files(items, {}, disk, project, problems);
                       const auto written = project::write_intake_files(std::filesystem::u8path(root), files, problems);
                       input.intake_result = std::to_string(written.size()) +
                                             " 個のファイルを作りました。ブランチを切って PR で入れてください。";
                       if (problems.empty()) return true;
                       err = problems.front();
                       return false;
                   }), true);
    if (!input.intake_preview) return;
    std::vector<std::string> problems;
    for (const auto& f : project::intake_files(items, {}, probe, project, problems)) {
        box.label(f.path);
        box.muted(f.text);
    }
}

void build_row(ViewBuilder& list, project::Launcher& launcher, LauncherInput& input, const LauncherScreen& screen,
               const std::function<void()>& changed, const project::LauncherRow& row,
               const project::DevServerStatus& status) {
    list.name_next("detail");
    ViewBuilder p = list.panel(4);
    {
        ViewBuilder head = p.row(8);
        head.label(row.name.empty() ? row.source : row.name);
        if (screen.devserver != nullptr && status.running && status.source == row.source) {
            head.label("(配信中)", &p.theme().ok);
        } else if (screen.devserver == nullptr && row.open) {
            head.label("(開いています)", &p.theme().ok);
        }
        if (row.missing) head.label("プロフィールが見つかりません", &p.theme().warn);
    }
    p.muted((row.root.empty() ? row.source : row.root) + "    様式: " + (row.style.empty() ? "不明" : row.style) +
            "    用途: " + (row.domain.empty() ? "未設定" : row.domain));
    p.muted(row.last_opened.empty() ? "未起動" : "最後に起動: " + row.last_opened);
    ViewBuilder actions = p.row(8);
    const std::string source = row.source;
    if (screen.devserver != nullptr) {
        build_server_actions(actions, *screen.devserver, input, changed, row, status);
    } else if (!row.missing) {
        actions.name_next("open");
        actions.button("開く", operation(input, changed, [&launcher, source](std::string& err) {
                           return launcher.open(source, err);
                       }), true);
    }
    if (screen.local && row.recent) {
        actions.name_next("remove");
        actions.button("一覧から外す", operation(input, changed, [&launcher, source](std::string& err) {
                           return launcher.remove(source, err);
                       }));
    }
    if (launcher.plugins() == nullptr || row.missing) return;
    const bool shown = input.intake_source == row.source;
    actions.name_next("intake");
    actions.button(shown ? "インテークを閉じる" : "インテーク", [&input, changed, source, shown] {
        input.intake_source = shown ? std::string() : source;
        input.intake_preview = false;
        input.intake_result.clear();
        if (changed) changed();
    });
    if (shown) build_intake(p, launcher, input, screen, changed, row);
}

} // namespace

void build_launcher(ViewBuilder& b, project::Launcher& launcher, LauncherInput& input, const LauncherScreen& screen,
                    const std::function<void()>& changed) {
    b.title("Ergo Studio");
    b.label("プロジェクト", nullptr, b.theme().title_size);
    const project::DevServerStatus status = screen.devserver ? screen.devserver->status() : project::DevServerStatus{};
    if (screen.devserver != nullptr) build_server_status(b, status);
    const std::string notice = launcher.notice();
    if (!notice.empty()) b.label(notice, &b.theme().warn);
    if (!input.error.empty()) b.label(input.error, &b.theme().error);
    const auto rows = launcher.rows();
    if (rows.empty()) b.muted("プロジェクトがありません。プロフィール (*.json) のパスを入れて追加してください。");
    if (!rows.empty()) {
        b.name_next("projects");
        auto workspace = b.row(16);
        auto list = workspace.panel(4);
        const auto* selected = &rows.front();
        for (const auto& row : rows)
            if (row.source == input.selected_source) selected = &row;
        for (const auto& row : rows) {
            list.list_item(row.name.empty() ? row.source : row.name, row.source == selected->source,
                           [&input, changed, source = row.source] {
                               input.selected_source = source;
                               if (changed) changed();
                           }, row.missing ? "見つかりません" : row.last_opened);
        }
        build_row(workspace, launcher, input, screen, changed, *selected, status);
    }
    if (!screen.local) return;
    b.button(input.reduced_motion ? "動きを減らす：オン" : "動きを減らす：オフ", [&input, changed] {
        input.reduced_motion = !input.reduced_motion;
        if (changed) changed();
    });
    b.separator();
    ViewBuilder add = b.row(8);
    add.name_next("add-path");
    const ClickFn add_now = operation(input, changed, [&launcher, &input](std::string& err) {
        if (!launcher.add(input.add_path, err)) return false;
        input.add_path.clear();
        return true;
    });
    add.text_field(input.add_path, "プロフィール (.json) のパス", 420, add_now);
    add.name_next("add");
    add.button("追加", add_now);
}

void build_project_bar(ViewBuilder& b, const project::ProjectRef& project, ClickFn back) {
    ViewBuilder bar = b.row(10);
    bar.label("Ergo Studio", &b.theme().accent);
    bar.label(project.name.empty() ? project.source : project.name, nullptr, b.theme().title_size);
    bar.muted(project.root);
    bar.name_next("back");
    bar.button("ランチャーへ戻る", std::move(back));
}

} // namespace ergo::studio::ui
