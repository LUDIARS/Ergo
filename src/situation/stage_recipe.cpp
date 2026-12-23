#include "ergo/situation/stage_recipe.h"

#include "json_util.h"

#include <cmath>
#include <utility>

namespace ergo::situation {

namespace {

namespace jsonm = ::ergo::common::jsonm;

constexpr std::size_t kMaxRecipeBytes = 1024 * 1024;

bool id_char(char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); }

bool read_vec3(const jsonm::JsonValue* v, double out[3]) {
    if (!v || !v->is_array() || !v->a || v->a->size() != 3) return false;
    for (std::size_t i = 0; i < 3; ++i) {
        const jsonm::JsonValue& n = (*v->a)[i];
        if (!n.is_number() || !std::isfinite(n.n)) return false;
        out[i] = n.n;
    }
    return true;
}

jsonm::JsonValue write_vec3(const double v[3]) {
    auto list = jsonm::JsonValue::make_array();
    for (std::size_t i = 0; i < 3; ++i) list.push(jsonm::JsonValue::make_number(v[i]));
    return list;
}

bool read_values(const jsonm::JsonValue* v, const char* what, std::map<std::string, Value>& out, std::string& err) {
    if (!v) return true;
    if (!v->is_object() || !v->o || v->o->size() > kMaxRecipeValues) {
        err = std::string(what) + " must be an object of at most " + std::to_string(kMaxRecipeValues) + " values";
        return false;
    }
    for (const auto& [name, item] : *v->o) {
        Value value;
        if (name.empty() || !detail::value_from_json(item, value)) {
            err = std::string(what) + "." + name + " must be a bool, a number or a string";
            return false;
        }
        out.emplace(name, std::move(value));
    }
    return true;
}

bool read_scenes(const jsonm::JsonValue* v, std::vector<std::string>& out, std::string& err) {
    if (!v) return true;
    if (!v->is_array() || !v->a || v->a->size() > kMaxRecipeScenes) {
        err = "scenes must be a list of at most " + std::to_string(kMaxRecipeScenes) + " entries";
        return false;
    }
    for (const jsonm::JsonValue& item : *v->a) {
        const std::string file = item.is_object() ? detail::string_member(item, "file") : std::string();
        if (file.empty()) {
            err = "a scenes entry needs a file";
            return false;
        }
        out.push_back(file);
    }
    return true;
}

bool read_cast(const jsonm::JsonValue* v, std::vector<RecipeCast>& out, std::string& err) {
    if (!v) return true;
    if (!v->is_array() || !v->a || v->a->size() > kMaxRecipeCast) {
        err = "cast must be a list of at most " + std::to_string(kMaxRecipeCast) + " entries";
        return false;
    }
    for (const jsonm::JsonValue& item : *v->a) {
        RecipeCast cast;
        cast.scene = item.is_object() ? detail::string_member(item, "scene") : std::string();
        if (cast.scene.empty()) {
            err = "a cast entry needs a scene";
            return false;
        }
        if (const jsonm::JsonValue* active = item.find("active")) {
            if (!active->is_bool()) {
                err = "cast.active must be a bool";
                return false;
            }
            cast.has_active = true;
            cast.active     = active->b;
        }
        if (const jsonm::JsonValue* actors = item.find("actors")) {
            if (!actors->is_object() || !actors->o || actors->o->size() > kMaxRecipeActors) {
                err = "cast.actors must be an object of at most " + std::to_string(kMaxRecipeActors) + " actors";
                return false;
            }
            for (const auto& [name, flag] : *actors->o) {
                if (name.empty() || !flag.is_bool()) {
                    err = "cast.actors." + name + " must be a bool";
                    return false;
                }
                cast.actors.emplace(name, flag.b);
            }
        }
        out.push_back(std::move(cast));
    }
    return true;
}

bool read_camera(const jsonm::JsonValue* v, StageRecipe& out, std::string& err) {
    if (!v) return true;
    CameraSpec camera;
    camera.scene = v->is_object() ? detail::string_member(*v, "scene") : std::string();
    bool bad = false;
    detail::number_member(*v, "fov_deg", 1.0, 179.0, camera.fov_deg, bad);
    if (camera.scene.empty() || bad || !read_vec3(v->find("pos"), camera.pos) ||
        !read_vec3(v->find("target"), camera.target)) {
        err = "camera needs scene, pos [x,y,z], target [x,y,z] and an fov_deg in 1..179";
        return false;
    }
    out.has_camera = true;
    out.camera     = std::move(camera);
    return true;
}

bool read_assets(const jsonm::JsonValue* v, StageRecipe& out, std::string& err) {
    if (!v) return true;
    if (!v->is_array() || !v->a || v->a->size() > kMaxRecipeAssets) {
        err = "assets must be a list of at most " + std::to_string(kMaxRecipeAssets) + " names";
        return false;
    }
    out.has_assets = true;
    for (const jsonm::JsonValue& item : *v->a) {
        if (!item.is_string() || item.s.empty()) {
            err = "an assets entry is a non-empty string";
            return false;
        }
        out.assets.push_back(item.s);
    }
    return true;
}

} // namespace

bool operator==(const CameraSpec& a, const CameraSpec& b) {
    if (a.scene != b.scene || a.fov_deg != b.fov_deg) return false;
    for (std::size_t i = 0; i < 3; ++i) {
        if (a.pos[i] != b.pos[i] || a.target[i] != b.target[i]) return false;
    }
    return true;
}

bool parse_stage_recipe(std::string_view json, StageRecipe& out, std::string& err) {
    jsonm::JsonValue root;
    if (!detail::parse_object(json, kMaxRecipeBytes, root)) {
        err = "not a JSON object (or larger than 1 MiB)";
        return false;
    }
    const std::string schema = detail::string_member(root, "schema");
    if (schema != "ergo-situation-stage-v1") {
        err = "schema is '" + schema + "', expected ergo-situation-stage-v1";
        return false;
    }
    StageRecipe recipe;
    recipe.id        = detail::string_member(root, "id");
    recipe.situation = detail::string_member(root, "situation");
    recipe.title     = detail::string_member(root, "title");
    if (!is_valid_recipe_id(recipe.id)) {
        err = "id '" + recipe.id + "' is not <id> or <id>/<id>";
        return false;
    }
    if (!read_scenes(root.find("scenes"), recipe.scenes, err)) return false;
    if (!read_cast(root.find("cast"), recipe.cast, err)) return false;
    if (!read_values(root.find("blackboard"), "blackboard", recipe.blackboard, err)) return false;
    if (!read_values(root.find("facts"), "facts", recipe.facts, err)) return false;
    if (!read_camera(root.find("camera"), recipe, err)) return false;
    if (!read_assets(root.find("assets"), recipe, err)) return false;
    if (const jsonm::JsonValue* locator = root.find("locator")) {
        if (!locator->is_null()) recipe.locator_json = jsonm::serialize(*locator);
    }
    if (const jsonm::JsonValue* pin = root.find("pin")) {
        if (!pin->is_bool()) {
            err = "pin must be a bool";
            return false;
        }
        recipe.pin = pin->b;
    }
    out = std::move(recipe);
    return true;
}

std::string to_json(const StageRecipe& recipe) {
    auto root = jsonm::JsonValue::make_object();
    root.set("schema", jsonm::JsonValue::make_string("ergo-situation-stage-v1"));
    root.set("id", jsonm::JsonValue::make_string(recipe.id));
    if (!recipe.situation.empty()) root.set("situation", jsonm::JsonValue::make_string(recipe.situation));
    if (!recipe.title.empty()) root.set("title", jsonm::JsonValue::make_string(recipe.title));
    if (!recipe.scenes.empty()) {
        auto scenes = jsonm::JsonValue::make_array();
        for (const std::string& file : recipe.scenes) {
            auto entry = jsonm::JsonValue::make_object();
            entry.set("file", jsonm::JsonValue::make_string(file));
            scenes.push(std::move(entry));
        }
        root.set("scenes", std::move(scenes));
    }
    if (!recipe.cast.empty()) {
        auto cast = jsonm::JsonValue::make_array();
        for (const RecipeCast& item : recipe.cast) {
            auto entry = jsonm::JsonValue::make_object();
            entry.set("scene", jsonm::JsonValue::make_string(item.scene));
            if (item.has_active) entry.set("active", jsonm::JsonValue::make_bool(item.active));
            if (!item.actors.empty()) {
                auto actors = jsonm::JsonValue::make_object();
                for (const auto& [name, flag] : item.actors) actors.set(name, jsonm::JsonValue::make_bool(flag));
                entry.set("actors", std::move(actors));
            }
            cast.push(std::move(entry));
        }
        root.set("cast", std::move(cast));
    }
    if (!recipe.blackboard.empty()) {
        auto values = jsonm::JsonValue::make_object();
        for (const auto& [name, value] : recipe.blackboard) values.set(name, detail::value_to_json(value));
        root.set("blackboard", std::move(values));
    }
    if (!recipe.facts.empty()) {
        auto values = jsonm::JsonValue::make_object();
        for (const auto& [name, value] : recipe.facts) values.set(name, detail::value_to_json(value));
        root.set("facts", std::move(values));
    }
    if (recipe.has_camera) {
        auto camera = jsonm::JsonValue::make_object();
        camera.set("scene", jsonm::JsonValue::make_string(recipe.camera.scene));
        camera.set("pos", write_vec3(recipe.camera.pos));
        camera.set("target", write_vec3(recipe.camera.target));
        camera.set("fov_deg", jsonm::JsonValue::make_number(recipe.camera.fov_deg));
        root.set("camera", std::move(camera));
    }
    if (recipe.has_assets) {
        auto assets = jsonm::JsonValue::make_array();
        for (const std::string& asset : recipe.assets) assets.push(jsonm::JsonValue::make_string(asset));
        root.set("assets", std::move(assets));
    }
    if (!recipe.locator_json.empty()) {
        jsonm::JsonValue locator;
        if (jsonm::parse(recipe.locator_json, locator, detail::small_document_limits(kMaxRecipeBytes))) {
            root.set("locator", std::move(locator));
        }
    }
    root.set("pin", jsonm::JsonValue::make_bool(recipe.pin));
    return jsonm::serialize(root);
}

std::string stage_file_name(const std::string& recipe_id) {
    std::string name;
    for (const char c : recipe_id) {
        if (c == '/') name += "__";
        else name.push_back(c);
    }
    return name + ".stage.json";
}

bool is_contained_relative_path(std::string_view path) {
    if (path.empty() || path.size() > 512) return false;
    if (path.front() == '/' || path.back() == '/') return false;
    std::size_t start = 0;
    while (start <= path.size()) {
        std::size_t end = path.find('/', start);
        if (end == std::string_view::npos) end = path.size();
        const std::string_view part = path.substr(start, end - start);
        if (part.empty() || part == "." || part == "..") return false;
        for (const char c : part) {
            if (c == '\\' || c == ':' || static_cast<unsigned char>(c) < 0x20) return false;
        }
        start = end + 1;
    }
    return true;
}

bool is_valid_id(std::string_view id) {
    if (id.empty() || id.size() > 64 || !id_char(id.front())) return false;
    for (const char c : id) {
        if (!id_char(c) && c != '-') return false;
    }
    return true;
}

bool is_valid_recipe_id(std::string_view id) {
    const std::size_t slash = id.find('/');
    if (slash == std::string_view::npos) return is_valid_id(id);
    return is_valid_id(id.substr(0, slash)) && is_valid_id(id.substr(slash + 1));
}

} // namespace ergo::situation
