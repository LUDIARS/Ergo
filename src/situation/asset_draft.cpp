#include "asset_draft.h"

#include "draft_text.h"
#include "json_text.h"
#include "ergo/common/json_min.h"

#include <utility>

namespace ergo::situation {

namespace detail {

namespace {

constexpr int         kAmbienceSeconds = 20;
constexpr std::size_t kMaxLabels       = 4;

AssetRequest start_request(const std::string& id, const std::string& kind, const AnalysisConfig& config) {
    AssetRequest out;
    out.id      = id;
    out.kind    = kind;
    out.license = config.license;
    if (const auto it = config.bind.find(kind); it != config.bind.end()) out.bind = it->second;
    return out;
}

void add_moods(std::vector<std::string>& list, const CardSummary& seen) {
    for (const std::string& word : common_words(seen.mood, seen, kMaxCardMoods)) add_word(list, word);
}

/// "<scene>の<what>" or just "<what>".
std::string titled(const std::string& scene, const std::string& what) {
    return scene.empty() ? what : scene + "の" + what;
}

std::string with_list(std::string text, const std::string& list) {
    return list.empty() ? text : text + "。" + list;
}

std::vector<AssetRequest> draft_ambience(const std::string& scope, const CardSummary& seen,
                                         const Vocabulary& vocabulary, const AnalysisConfig& config) {
    const std::vector<std::string> sounds = common_words(seen.sound_sources, seen, kMaxCardListItems);
    if (sounds.empty()) return {};
    AssetRequest out = start_request(scope + "/ambience", "sound.ambience", config);
    out.intent       = with_list(titled(scene_words(seen, vocabulary), "環境音"),
                                 label_list(sounds, vocabulary, kMaxLabels));
    add_word(out.must, seen.indoor.value);
    add_word(out.must, seen.place.value);
    out.want = sounds;
    add_word(out.want, seen.time.value);
    add_moods(out.want, seen);
    out.has_loop    = true;
    out.loop        = true;
    out.min_seconds = kAmbienceSeconds;
    return {std::move(out)};
}

/// Sounds that come up now and then: one request each, with the screens they were seen on.
std::vector<AssetRequest> draft_effects(const std::string& scope, const CardSummary& seen,
                                        const Vocabulary& vocabulary, const AnalysisConfig& config,
                                        const std::string& shot_prefix) {
    std::vector<AssetRequest> out;
    for (const CountedWord& sound : seen.sound_sources) {
        if (seen.is_common(sound) || !is_telling(sound.word)) continue;
        AssetRequest request = start_request(scope + "/sfx-" + slug(sound.word), "sound.sfx", config);
        request.intent       = titled(scene_words(seen, vocabulary), "効果音") + "。" + vocabulary.label(sound.word);
        request.must         = {sound.word};
        add_word(request.want, seen.indoor.value);
        add_word(request.want, seen.place.value);
        request.has_loop = true;
        if (const std::size_t star = request.bind.key.find('*'); star != std::string::npos) {
            request.bind.key.replace(star, 1, sound.word);
        }
        request.evidence = pick_evidence(seen.sound_shots.at(sound.word), shot_prefix);
        out.push_back(std::move(request));
    }
    return out;
}

std::vector<AssetRequest> draft_music(const std::string& scope, const CardSummary& seen,
                                      const Vocabulary& vocabulary, const AnalysisConfig& config) {
    AssetRequest out = start_request(scope + "/music", "sound.music", config);
    add_word(out.want, seen.place.value);
    add_word(out.want, seen.time.value);
    add_moods(out.want, seen);
    if (out.want.empty()) return {};
    out.intent   = with_list(titled(scene_words(seen, vocabulary), "音楽"),
                             label_list(common_words(seen.mood, seen, kMaxCardMoods), vocabulary, kMaxCardMoods));
    out.has_loop = true;
    out.loop     = true;
    return {std::move(out)};
}

std::vector<AssetRequest> draft_look(const std::string& scope, const CardSummary& seen,
                                     const Vocabulary& vocabulary, const AnalysisConfig& config) {
    AssetRequest             out = start_request(scope + "/look", "look.preset", config);
    std::vector<std::string> light;
    add_word(light, seen.light_level.value);
    add_word(light, seen.light_tone.value);
    for (const std::string& word : common_words(seen.light_source, seen, kMaxCardListItems)) add_word(light, word);
    add_word(out.want, seen.place.value);
    add_word(out.want, seen.time.value);
    add_word(out.want, seen.weather.value);
    for (const std::string& word : light) add_word(out.want, word);
    if (out.want.empty()) return {};
    out.intent = titled(scene_words(seen, vocabulary), "絵作り");
    if (!light.empty()) out.intent += "。光は" + label_list(light, vocabulary, kMaxLabels);
    return {std::move(out)};
}

} // namespace

std::string asset_scope(const CardSummary& seen) {
    std::vector<std::string> parts;
    add_word(parts, seen.place.value);
    add_word(parts, seen.time.value);
    return join_slugs(parts);
}

std::vector<AssetRequest> draft_assets(const std::string& scope, const std::string& kind, const CardSummary& seen,
                                       const Vocabulary& vocabulary, const AnalysisConfig& config,
                                       const std::string& shot_prefix) {
    std::vector<AssetRequest> out;
    if (kind == "sound.ambience") out = draft_ambience(scope, seen, vocabulary, config);
    if (kind == "sound.sfx") out = draft_effects(scope, seen, vocabulary, config, shot_prefix);
    if (kind == "sound.music") out = draft_music(scope, seen, vocabulary, config);
    if (kind == "look.preset") out = draft_look(scope, seen, vocabulary, config);
    for (AssetRequest& request : out) {
        if (request.evidence.empty()) request.evidence = pick_evidence(seen.shots, shot_prefix);
    }
    return out;
}

std::vector<std::string> pick_evidence(const std::vector<std::string>& shots, const std::string& shot_prefix) {
    std::vector<std::string> out;
    if (shots.empty()) return out;
    for (const std::size_t index : {std::size_t{0}, shots.size() / 2, shots.size() - 1}) {
        const std::string shot = shot_prefix + shots[index];
        if (out.empty() || out.back() != shot) out.push_back(shot);
    }
    return out;
}

} // namespace detail

namespace {

namespace jsonm = ::ergo::common::jsonm;

jsonm::JsonValue names(const std::vector<std::string>& list) {
    auto out = jsonm::JsonValue::make_array();
    for (const std::string& item : list) out.push(jsonm::JsonValue::make_string(item));
    return out;
}

} // namespace

std::string to_json(const AssetRequest& request) {
    auto root = jsonm::JsonValue::make_object();
    root.set("schema", jsonm::JsonValue::make_string("clio-asset-request-v1"));
    root.set("id", jsonm::JsonValue::make_string(request.id));
    root.set("kind", jsonm::JsonValue::make_string(request.kind));
    root.set("intent", jsonm::JsonValue::make_string(request.intent));
    auto tags = jsonm::JsonValue::make_object();
    tags.set("must", names(request.must));
    tags.set("want", names(request.want));
    root.set("tags", std::move(tags));
    auto constraints = jsonm::JsonValue::make_object();
    if (request.has_loop) constraints.set("loop", jsonm::JsonValue::make_bool(request.loop));
    if (request.min_seconds > 0) constraints.set("min_seconds", jsonm::JsonValue::make_number(request.min_seconds));
    constraints.set("license", names(request.license));
    root.set("constraints", std::move(constraints));
    auto bind = jsonm::JsonValue::make_object();
    bind.set("channel", jsonm::JsonValue::make_string(request.bind.channel));
    bind.set("key", jsonm::JsonValue::make_string(request.bind.key));
    root.set("bind", std::move(bind));
    root.set("evidence", names(request.evidence));
    root.set("origin", jsonm::JsonValue::make_string("vlm"));
    return detail::json_pretty(root);
}

std::string asset_file_name(const std::string& asset_id) {
    std::string out;
    for (const char c : asset_id) {
        if (c == '/') out += "__";
        else out.push_back(c);
    }
    return out + ".asset.json";
}

} // namespace ergo::situation
