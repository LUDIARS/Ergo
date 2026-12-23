#include "contained_write.h"

#include "contained_files.h"

#include <filesystem>
#include <fstream>
#include <system_error>

namespace ergo::situation::detail {

namespace fs = std::filesystem;

bool write_contained_file(const std::string& root, const std::string& relative, std::string_view bytes,
                          std::string& err) {
    std::error_code ec;
    if (!fs::is_directory(fs::u8path(root), ec)) {
        err = "the root folder does not exist";
        return false;
    }
    fs::path target;
    if (!resolve_under(root, relative, target, err)) return false;
    fs::create_directories(target.parent_path(), ec);
    if (ec) {
        err = "'" + relative + "': the folder cannot be created";
        return false;
    }
    fs::path temporary = target;
    temporary += ".tmp";
    fs::remove(temporary, ec);   // a link left under this name would send the bytes elsewhere
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        out.flush();
        if (!out) {
            err = "'" + relative + "' cannot be written";
            out.close();
            fs::remove(temporary, ec);
            return false;
        }
    }
    fs::rename(temporary, target, ec);
    if (ec) {
        err = "'" + relative + "' cannot be replaced";
        fs::remove(temporary, ec);
        return false;
    }
    return true;
}

} // namespace ergo::situation::detail
