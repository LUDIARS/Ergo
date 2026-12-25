#include "ergo/atlas/package.h"
#include "package_decode.h"
#include "package_encode.h"
#include "ergo/common/json_min.h"
#include <fstream>
#include <stdexcept>

namespace ergo::atlas {
namespace fs = std::filesystem;
namespace {
constexpr std::size_t max_input=16u*1024u*1024u;
PackageResult fail(std::string message) { return {std::move(message),{}}; }
std::string read_input(const fs::path& path) {
    std::ifstream stream(path,std::ios::binary);
    if(!stream) throw std::runtime_error("cannot open input file");
    std::string bytes; char buf[8192];
    while(stream) {
        stream.read(buf,sizeof(buf)); const auto n=static_cast<std::size_t>(stream.gcount());
        if(n>max_input-bytes.size()) throw std::runtime_error("input file exceeds size limit");
        bytes.append(buf,n);
    }
    if(!stream.eof()) throw std::runtime_error("cannot read input file");
    return bytes;
}
std::string hex(const std::string& bytes) {
    constexpr char digits[]="0123456789abcdef";
    std::string out; out.reserve(bytes.size()*2);
    for(unsigned char c:bytes) {out.push_back(digits[c>>4]);out.push_back(digits[c&15]);}
    return out;
}
}
PackageResult build_package(const std::string& json,const Options& options) {
    try {
        const auto source=detail::decode_package_input(json);
        auto result=build(source,options);
        if(!result) return fail(result.detail);
        return {{}, detail::encode_package_output(result.output)};
    } catch(const std::exception& e) { return fail(e.what()); }
}
PackageResult build_package_file(const fs::path& input,const fs::path& output_dir,const Options& options) {
    // Publish manifest last. A reader must require manifest.json as a completion marker.
    bool created=false;
    std::vector<fs::path> created_files;
    try {
        auto result=build_package(read_input(input),options);
        if(!result) return result;
        if(!fs::create_directory(output_dir)) return fail("output directory already exists");
        created=true;
        auto write=[&](const FileArtifact& file, const std::string& filename) {
            const auto path = output_dir / filename;
            if (fs::exists(path)) throw std::runtime_error("unexpected output file already exists");
            created_files.push_back(path);
            std::ofstream stream(path,std::ios::binary|std::ios::trunc);
            if(!stream) throw std::runtime_error("cannot create output file");
            stream.write(file.bytes.data(),static_cast<std::streamsize>(file.bytes.size()));
            stream.close();
            if(!stream) throw std::runtime_error("cannot write output file");
        };
        for(std::size_t i=1;i<result.files.size();++i) write(result.files[i], result.files[i].filename);
        write(result.files[0], "manifest.json.pending");
        fs::rename(output_dir / "manifest.json.pending", output_dir / "manifest.json");
        return result;
    } catch(const std::exception& e) {
        // Only ever remove the new directory created by this invocation, never an existing one.
        if(created) {
            std::error_code ec;
            for (const auto& path : created_files) fs::remove(path, ec);
            fs::remove(output_dir, ec); // remove only if empty
        }
        return fail(e.what());
    }
}
std::string package_response(const PackageResult& result) {
    using J=common::jsonm::JsonValue;
    auto root=J::make_object();
    if(!result) root.set("error",J::make_string(result.error));
    else {
        auto files=J::make_array();
        for(const auto& file:result.files) {
            auto item=J::make_object();
            item.set("filename",J::make_string(file.filename));
            item.set("hex",J::make_string(hex(file.bytes)));
            files.push(std::move(item));
        }
        root.set("schema",J::make_string("ergo-atlas-package/1"));
        root.set("files",std::move(files));
    }
    return common::jsonm::serialize(root);
}
} // namespace ergo::atlas
