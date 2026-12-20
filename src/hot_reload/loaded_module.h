#pragma once
/// One generation of a game module: a private copy of the built library, loaded, with its entry point
/// resolved. Internal to ergo_hot_reload.
///
/// The build output is never loaded in place. On Windows a loaded DLL is locked, so the next build could
/// not overwrite it; elsewhere an overwrite under a loaded library is undefined. Each generation is copied
/// to <shadow_dir>/<stem>.gen<N><ext> first, and the copy is removed when the generation is released.
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>

#include "ergo/hot_reload/ergo_hot_api.h"

namespace ergo::hot_reload::detail {

class DynamicLibrary;

class LoadedModule {
    /// Only load() can make one; the key lets it use std::make_unique with a public constructor.
    struct LoadKey {
        explicit LoadKey() = default;
    };

public:
    enum class Error { None, CopyFailed, LoadFailed, NoEntryPoint };

    /// Copy `source` into `shadow_dir` as generation `generation`, load the copy and call its entry point.
    /// nullptr with `error` / `message` set on failure (nothing is left behind).
    static std::unique_ptr<LoadedModule> load(const std::filesystem::path& source,
                                              const std::filesystem::path& shadow_dir,
                                              std::uint64_t generation, Error& error, std::string& message);
    LoadedModule(LoadKey key, std::unique_ptr<DynamicLibrary> library, std::filesystem::path shadow_file,
                 const ErgoGameModule* module);
    ~LoadedModule();
    LoadedModule(const LoadedModule&)            = delete;
    LoadedModule& operator=(const LoadedModule&) = delete;

    /// What the entry point returned (may be null: the caller checks it with check_module()).
    [[nodiscard]] const ErgoGameModule* module() const noexcept { return module_; }
    [[nodiscard]] const std::filesystem::path& shadow_file() const noexcept { return shadow_file_; }

private:
    std::unique_ptr<DynamicLibrary> library_;
    std::filesystem::path           shadow_file_;
    const ErgoGameModule*           module_ = nullptr;
};

} // namespace ergo::hot_reload::detail
