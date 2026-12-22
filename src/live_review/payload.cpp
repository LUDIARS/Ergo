#include "ergo/live_review/payload.h"

#include <cstdint>
#include <map>

#include "json_writer.h"
#include "text.h"

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

namespace ergo::live_review {

namespace {

const char* kind_name(AnnotationKind kind) {
    switch (kind) {
    case AnnotationKind::Select: return "select";
    case AnnotationKind::Pen:    return "pen";
    case AnnotationKind::Layout: return "layout";
    }
    return "select";
}

void write_rect(detail::JsonWriter& w, const NormRect& r) {
    w.begin_array();
    w.integer(r.x);
    w.integer(r.y);
    w.integer(r.w);
    w.integer(r.h);
    w.end_array();
}

void write_host_rect(detail::JsonWriter& w, const HostRect& r) {
    w.begin_array();
    w.number(r.x, 3);
    w.number(r.y, 3);
    w.number(r.w, 3);
    w.number(r.h, 3);
    w.end_array();
}

void write_target(detail::JsonWriter& w, const TargetRef& t) {
    w.begin_object();
    w.key("kind");
    w.string(t.kind);
    w.key("id");
    w.string(detail::truncate_utf8(t.id, kMaxTargetTextChars));
    w.key("path");
    w.string(detail::truncate_utf8(t.path, kMaxTargetTextChars));
    w.key("label");
    w.string(detail::truncate_utf8(t.label, kMaxTargetTextChars));
    w.key("attrs");
    w.raw(detail::checked_attrs(t.attrs_json, kMaxAttrsBytes));
    w.end_object();
}

void write_shot(detail::JsonWriter& w, const Shot& shot, const std::string& id) {
    w.begin_object();
    w.key("id");
    w.string(id);
    w.key("scene");
    w.begin_object();
    if (!shot.scene.layout_id.empty()) {
        w.key("layoutId");
        w.string(shot.scene.layout_id);
    }
    if (!shot.scene.frame_id.empty()) {
        w.key("frameId");
        w.string(shot.scene.frame_id);
    }
    if (!shot.scene.name.empty()) {
        w.key("name");
        w.string(shot.scene.name);
    }
    w.end_object();
    w.key("viewport");
    w.begin_object();
    w.key("width");
    w.integer(shot.viewport.width);
    w.key("height");
    w.integer(shot.viewport.height);
    w.key("scale");
    w.number(shot.viewport.dpi_scale, 3);
    w.end_object();
    w.key("frame");
    w.integer(static_cast<std::int64_t>(shot.frame));
    w.key("worldTime");
    w.number(shot.world_time, 3);
    w.key("paused");
    w.boolean(shot.paused);
    if (shot.image && !shot.image->data.empty()) {
        w.key("image");
        w.begin_object();
        w.key("contentType");
        w.string(shot.image->content_type);
        w.key("dataBase64");
        w.string(detail::base64_encode(shot.image->data));
        w.end_object();
    }
    w.end_object();
}

void write_annotation(detail::JsonWriter& w, const Annotation& a, const std::string& id,
                      const std::string& shot_id) {
    w.begin_object();
    w.key("id");
    w.string(id);
    w.key("shotId");
    w.string(shot_id);
    w.key("kind");
    w.string(kind_name(a.kind));
    w.key("note");
    w.string(detail::sanitize_note(a.note, kMaxNoteChars));
    if (a.kind == AnnotationKind::Pen) {
        w.key("strokes");
        w.begin_array();
        for (const Stroke& s : a.strokes) {
            w.begin_array();
            for (const int v : s) w.integer(v);
            w.end_array();
        }
        w.end_array();
    } else {
        if (a.rect) {
            w.key("rect");
            write_rect(w, *a.rect);
        }
        if (a.kind == AnnotationKind::Layout && a.to_rect) {
            w.key("toRect");
            write_rect(w, *a.to_rect);
        }
        w.key("target");
        if (a.target) {
            write_target(w, *a.target);
        } else {
            w.null();
        }
        if (a.kind == AnnotationKind::Layout && a.host) {
            w.key("host");
            w.begin_object();
            w.key("unit");
            w.string(detail::truncate_utf8(a.host->unit, 32));
            w.key("from");
            write_host_rect(w, a.host->from);
            w.key("to");
            write_host_rect(w, a.host->to);
            w.end_object();
        }
    }
    w.end_object();
}

} // namespace

std::string build_payload(const Submission& submission) {
    // Shot serial -> "sN", in the given shot order, only for shots an annotation refers to.
    std::map<std::uint32_t, bool> referenced;
    for (const Annotation& a : submission.annotations) referenced[a.shot] = true;
    std::map<std::uint32_t, std::string> shot_ids;
    std::size_t next_shot = 1;
    for (const Shot& s : submission.shots) {
        if (referenced.count(s.serial) && !shot_ids.count(s.serial)) {
            shot_ids[s.serial] = "s" + std::to_string(next_shot++);
        }
    }

    detail::JsonWriter w;
    w.begin_object();
    w.key("schema");
    w.string("pf-live-review/1");
    w.key("clientSubmissionId");
    w.string(submission.client_submission_id);
    w.key("createdAt");
    w.string(submission.created_at);
    w.key("app");
    w.begin_object();
    w.key("name");
    w.string(submission.app.name);
    w.key("build");
    w.string(submission.app.build);
    w.key("platform");
    w.string(detail::truncate_utf8(submission.app.platform, 32));
    w.key("engine");
    w.string(submission.app.engine);
    w.end_object();

    w.key("shots");
    w.begin_array();
    std::map<std::uint32_t, bool> written;
    for (const Shot& s : submission.shots) {
        const auto it = shot_ids.find(s.serial);
        if (it == shot_ids.end() || written.count(s.serial)) continue;
        written[s.serial] = true;
        write_shot(w, s, it->second);
    }
    w.end_array();

    w.key("annotations");
    w.begin_array();
    std::size_t next_annotation = 1;
    for (const Annotation& a : submission.annotations) {
        const auto it = shot_ids.find(a.shot);
        if (it == shot_ids.end()) continue;
        write_annotation(w, a, "a" + std::to_string(next_annotation++), it->second);
    }
    w.end_array();
    w.end_object();
    return w.take();
}

const char* current_platform() {
#if defined(__EMSCRIPTEN__)
    return "web";
#elif defined(_WIN32)
    return "windows";
#elif defined(__ANDROID__)
    return "android";
#elif defined(__APPLE__)
#if defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE
    return "ios";
#else
    return "macos";
#endif
#elif defined(__linux__)
    return "linux";
#else
    return "other";
#endif
}

} // namespace ergo::live_review
