#pragma once
/// Shared-library handle (LoadLibrary / dlopen). Internal to ergo_hot_reload.
#include <filesystem>
#include <memory>
#include <string>

namespace ergo::hot_reload::detail {

class DynamicLibrary {
    struct Key {  ///< only open() constructs one
        explicit Key() = default;
    };

public:
    /// nullptr with `err` set when the library cannot be loaded.
    static std::unique_ptr<DynamicLibrary> open(const std::filesystem::path& file, std::string& err);
    DynamicLibrary(Key, void* handle) : handle_(handle) {}
    ~DynamicLibrary();
    DynamicLibrary(const DynamicLibrary&)            = delete;
    DynamicLibrary& operator=(const DynamicLibrary&) = delete;

    /// nullptr when the library does not export `name`.
    void* symbol(const char* name) const;

private:
    void* handle_;
};

} // namespace ergo::hot_reload::detail
