#include <ergo/atlas/package.h>
#include <ergo/common/json_min.h>
#include <gtest/gtest.h>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
namespace {
namespace fs=std::filesystem;
using namespace ergo::atlas;
using J=ergo::common::jsonm::JsonValue;
using namespace ergo::common::jsonm;
std::string vertex() { return R"({"position":[0,0,0],"normal":[0,0,1],"uv":[0,0],"color":[1,1,1,1]})"; }
std::string asset(const std::string& id,const std::string& material) {
    return "{\"id\":\""+id+"\",\"partition\":\"cell\",\"primitives\":[{\"id\":\"p\",\"material\":\""+material+
        "\",\"vertices\":["+vertex()+","+vertex()+","+vertex()+"],\"indices\":[0,1,2]}]}";
}
std::string fixture(bool reverse=false) {
    auto a=asset("building","m"), b=asset("prop","m"), c=asset("flower","f");
    return R"({"schema":"ergo-atlas-input/1","textures":[{"id":"t","semantic":"baseColor","width":2,"height":1,"wrapU":"repeat","wrapV":"clamp","rgba8":"ff0000ff0000ffff"}],"materials":[{"id":"m","pipeline":"static","textures":["t","","",""]},{"id":"f","pipeline":"static","independent":true}],"assets":[)" +
      (reverse ? c+","+b+","+a : a+","+b+","+c)+"]}";
}
struct Temp {
    fs::path root;
    Temp() {
        root=fs::temp_directory_path()/("ergo-atlas-test-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        if(!fs::create_directory(root)) throw std::runtime_error("temp conflict");
    }
    ~Temp(){std::error_code ec;fs::remove_all(root,ec);}
};
void write(const fs::path& p,const std::string& bytes){std::ofstream f(p,std::ios::binary);f<<bytes;}
std::string read(const fs::path& p){std::ifstream f(p,std::ios::binary);return {std::istreambuf_iterator<char>(f),{}};}
Options opt(){Options o;o.max_page_edge=16;o.padding=1;return o;}
}
TEST(AtlasPackage, FileToImagesAndMeshReadBack) {
    Temp temp;
    write(temp.root/"source.json",fixture());
    auto result=build_package_file(temp.root/"source.json",temp.root/"build",opt());
    ASSERT_TRUE(result);
    ASSERT_EQ(result.files.size(),2u);
    EXPECT_EQ(read(temp.root/"source.json"),fixture());
    const auto manifest=read(temp.root/"build"/"manifest.json");
    J root; ASSERT_TRUE(parse(manifest,root));
    EXPECT_EQ(root.find("schema")->s,std::string("ergo-atlas-output/1"));
    EXPECT_EQ(root.find("outputTriangles")->n,3);
    ASSERT_EQ(root.find("batches")->a->size(),2u);
    bool merged=false, separate=false;
    for(const auto& b:*root.find("batches")->a){
        if(b.find("independentAsset")->s.empty()) {
            merged=true; EXPECT_EQ(b.find("ranges")->a->size(),2u);
            EXPECT_EQ(b.find("vertices")->a->size(),6u);
            EXPECT_EQ(b.find("indices")->a->at(5).n,5);
        } else {separate=true;EXPECT_EQ(b.find("ranges")->a->size(),1u);}
    }
    EXPECT_TRUE(merged && separate);
    const auto& page=root.find("pages")->a->at(0);
    const auto image=read(temp.root/"build"/page.find("file")->s);
    auto w=static_cast<std::size_t>(page.find("width")->n),h=static_cast<std::size_t>(page.find("height")->n);
    EXPECT_EQ(image.size(),18+4*w*h);
    ASSERT_EQ(static_cast<unsigned char>(image[2]),2u);
    ASSERT_EQ(static_cast<unsigned char>(image[16]),32u);
    ASSERT_EQ(static_cast<unsigned char>(image[17]),0x28u);
    const auto& tile=root.find("bindings")->a->at(0).find("levels")->a->at(0);
    auto x=static_cast<std::size_t>(tile.find("x")->n),y=static_cast<std::size_t>(tile.find("y")->n);
    const auto pixel=18+4*(y*w+x);
    EXPECT_EQ(static_cast<unsigned char>(image[pixel+2]),255u);
    EXPECT_EQ(static_cast<unsigned char>(image[pixel]),0u);
    EXPECT_EQ(static_cast<unsigned char>(image[pixel+4]),255u);
    EXPECT_EQ(static_cast<unsigned char>(image[pixel+6]),0u);
    // Existing output is not overwritten.
    auto refused=build_package_file(temp.root/"source.json",temp.root/"build",opt());
    EXPECT_FALSE(refused);
    EXPECT_EQ(read(temp.root/"build"/"manifest.json"),manifest);
    EXPECT_EQ(read(temp.root/"build"/page.find("file")->s),image);
}
TEST(AtlasPackage, DeterminismAndEnvelope) {
    const auto a=build_package(fixture(),opt()),b=build_package(fixture(true),opt());
    ASSERT_TRUE(a);ASSERT_TRUE(b);ASSERT_EQ(a.files.size(),b.files.size());
    for(std::size_t i=0;i<a.files.size();++i){
        EXPECT_EQ(a.files[i].filename,b.files[i].filename);
        EXPECT_EQ(a.files[i].bytes,b.files[i].bytes);
    }
    J response; ASSERT_TRUE(parse(package_response(a),response));
    EXPECT_EQ(response.find("schema")->s,std::string("ergo-atlas-package/1"));
    EXPECT_EQ(response.find("files")->a->size(),a.files.size());
    EXPECT_EQ(response.find("files")->a->at(1).find("hex")->s.size(),a.files[1].bytes.size()*2);
}
TEST(AtlasPackage, MalformedNoOutput) {
    Temp temp;
    auto invalid=fixture();auto pos=invalid.find("ff0000ff");invalid.replace(pos,1,"x");
    write(temp.root/"source.json",invalid);
    auto bad=build_package_file(temp.root/"source.json",temp.root/"out",opt());
    EXPECT_FALSE(bad);EXPECT_TRUE(bad.files.empty());EXPECT_FALSE(fs::exists(temp.root/"out"));
    EXPECT_FALSE(build_package("{",opt()));
    EXPECT_FALSE(build_package(R"({"schema":"wrong","schema":"ergo-atlas-input/1","assets":[],"materials":[],"textures":[]})",opt()));
    invalid=fixture(); invalid.replace(invalid.find("\"width\":2"),9,"\"width\":2e");
    EXPECT_FALSE(build_package(invalid,opt()));
    EXPECT_FALSE(build_package(R"({"schema":"other","assets":[],"materials":[],"textures":[]})",opt()));
    invalid=fixture(); invalid.replace(invalid.find("[0,1,2]"),7,"[0,1,9]");
    EXPECT_FALSE(build_package(invalid,opt()));
    invalid=fixture();invalid.replace(invalid.find("\"width\":2"),9,"\"width\":2.1");
    EXPECT_FALSE(build_package(invalid,opt()));
}
