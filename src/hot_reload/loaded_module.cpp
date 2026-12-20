#include "loaded_module.h"

#include <system_error>

#include "dynamic_library.h"

namespace ergo::hot_reload::detail {

namespace {

std::filesystem::path shadow_path(const std::filesystem::path& source, const std::filesystem::path& shadow_dir,
                                  std::uint64_t generation) {
    std::filesystem::path name = source.stem();
    name += ".gen" + std::to_string(generation);
    name += source.extension();
    return shadow_dir / name;
}

void remove_quietly(const std::filesystem::path& file) {
    std::error_code ec;
    std::filesystem::remove(file, ec);
}

} // namespace

std::unique_ptr<LoadedModule> LoadedModule::load(const std::filesystem::path& source,
                                                 const std::filesystem::path& shadow_dir, std::uint64_t generation,
                                                 Error& error, std::string& message) {
    std::error_code ec;
    std::filesystem::create_directories(shadow_dir, ec);
    const auto shadow = shadow_path(source, shadow_dir, generation);
    std::filesystem::copy_file(source, shadow, std::filesystem::copy_options::overwrite_existing, ec);
    if (ec) {
        error   = Error::CopyFailed;
        message = "cannot copy " + source.string() + " to " + shadow.string() + ": " + ec.message();
        return nullptr;
    }

    std::string load_error;
    auto library = DynamicLibrary::open(shadow, load_error);
    if (!library) {
        remove_quietly(shadow);
        error   = Error::LoadFailed;
        message = source.string() + ": " + load_error;
        return nullptr;
    }

    auto* entry = reinterpret_cast<ergo_hot_get_module_fn>(library->symbol(ERGO_HOT_ENTRY_SYMBOL));
    if (entry == nullptr) {
        library.reset();
        remove_quietly(shadow);
        error   = Error::NoEntryPoint;
        message = source.string() + " does not export " ERGO_HOT_ENTRY_SYMBOL;
        return nullptr;
    }

    error = Error::None;
    message.clear();
    return std::make_unique<LoadedModule>(LoadKey{}, std::move(library), shadow, entry());
}

LoadedModule::LoadedModule(LoadKey /*key*/, std::unique_ptr<DynamicLibrary> library, std::filesystem::path shadow_file,
                           const ErgoGameModule* module)
    : library_(std::move(library)), shadow_file_(std::move(shadow_file)), module_(module) {}

LoadedModule::~LoadedModule() {
    library_.reset();  // unload before the copy can be deleted (Windows keeps a loaded DLL locked)
    remove_quietly(shadow_file_);
}

} // namespace ergo::hot_reload::detail
