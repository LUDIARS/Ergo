#pragma once
/// Live review settings (§5.2 Config). The URL comes from the host (Pf catalog value PRAEFORMA_URL); nothing
/// is embedded in code. The token is kept in memory only.

#include <string>

namespace ergo::live_review {

struct Config {
    bool        enabled = false;      ///< false = the session allocates nothing (no thread, no file, §11)
    std::string praeforma_url;        ///< base URL of Praeforma
    std::string project_id;
    std::string token;                ///< optional bearer token; never stored nor logged
    std::string app_name;
    std::string app_build;
    std::string engine = "ergo";      ///< ergo / web / unity / other (§7)
    std::string storage_dir;          ///< outbox lives in <storage_dir>/outbox/
    bool        auto_pause_on_redline = true;  ///< "修正で自動停止" (§6.1)
    bool        send_layout = false;  ///< send kind: layout annotations (off by default in ②b, §13)
    std::string font_path;            ///< TrueType (.ttf / .ttc) for the UI drawn by _surface / _overlay; not bundled
    std::string shader_dir;           ///< _overlay: Pictor's ui_widget.{vert,frag}.spv (empty = RenderContext::shader_dir)
};

} // namespace ergo::live_review
