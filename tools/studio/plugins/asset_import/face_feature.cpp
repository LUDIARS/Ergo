#include "face_feature.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>

namespace ergo::studio::plugins::asset_import {
namespace {

float clamp01(float v) { return std::clamp(v, 0.0f, 1.0f); }

// GLSL smoothstep (also with edge0 > edge1, which GLSL leaves undefined
// but every implementation evaluates as this formula; the shader writes
// the reversed form as 1.0 - smoothstep(lo, hi, x) to stay defined).
float smoothstep(float edge0, float edge1, float x) {
    const float t = clamp01((x - edge0) / (edge1 - edge0));
    return t * t * (3.0f - 2.0f * t);
}

bool text_equal(const char* a, const char* b) {
    return a && b && std::strcmp(a, b) == 0;
}

bool contains_ci(const char* text, const char* needle) {
    if (!text) return false;
    const std::size_t n = std::strlen(needle);
    for (const char* p = text; *p; ++p) {
        std::size_t i = 0;
        while (i < n && p[i]
               && std::tolower(static_cast<unsigned char>(p[i]))
                      == std::tolower(static_cast<unsigned char>(needle[i])))
            ++i;
        if (i == n) return true;
    }
    return false;
}

std::array<float, 3> mix3(const std::array<float, 3>& a,
                          const std::array<float, 3>& b, float t) {
    return {a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t,
            a[2] + (b[2] - a[2]) * t};
}

std::array<float, 3> over(const std::array<float, 3>& base, const float color[3],
                          float alpha) {
    const float t = clamp01(alpha);
    return {base[0] + (color[0] - base[0]) * t,
            base[1] + (color[1] - base[1]) * t,
            base[2] + (color[2] - base[2]) * t};
}

} // namespace

std::optional<FaceFeatureMode> parse_face_feature_mode(const char* text) {
    if (text_equal(text, "0") || text_equal(text, "off"))
        return FaceFeatureMode::Off;
    if (text_equal(text, "1") || text_equal(text, "on")
        || text_equal(text, "fragment"))
        return FaceFeatureMode::Fragment;
    if (text_equal(text, "2") || text_equal(text, "tess")
        || text_equal(text, "tessellated"))
        return FaceFeatureMode::Tessellated;
    return std::nullopt;
}

const char* face_feature_mode_id(FaceFeatureMode mode) {
    switch (mode) {
        case FaceFeatureMode::Off: return "off";
        case FaceFeatureMode::Fragment: return "fragment";
        case FaceFeatureMode::Tessellated: return "tess";
    }
    return "off";
}

const char* face_feature_mode_name(FaceFeatureMode mode) {
    switch (mode) {
        case FaceFeatureMode::Off: return "顔SDF OFF";
        case FaceFeatureMode::Fragment: return "顔SDF";
        case FaceFeatureMode::Tessellated: return "顔SDF+テセレーション";
    }
    return "顔SDF OFF";
}

std::optional<FaceFeaturePreset> parse_face_feature_preset(const char* text) {
    if (text_equal(text, "generic")) return FaceFeaturePreset::Generic;
    if (text_equal(text, "banko")) return FaceFeaturePreset::Banko;
    if (text_equal(text, "suihime")) return FaceFeaturePreset::Suihime;
    return std::nullopt;
}

std::optional<bool> parse_glasses_correction(const char* text) {
    if (text_equal(text, "0") || text_equal(text, "off")
        || text_equal(text, "false"))
        return false;
    if (text_equal(text, "1") || text_equal(text, "on")
        || text_equal(text, "true"))
        return true;
    return std::nullopt;
}

FaceFeaturePreset face_preset_for_hint(const char* model_hint) {
    if (contains_ci(model_hint, "banko")) return FaceFeaturePreset::Banko;
    if (contains_ci(model_hint, "suihime")) return FaceFeaturePreset::Suihime;
    return FaceFeaturePreset::Generic;
}

const FaceFeatureParams& face_feature_params(FaceFeaturePreset preset) {
    // Layout measured from the v5 face textures (see face_feature.h);
    // colours are the sampled painted colours, converted to linear.
    static const FaceFeatureParams generic{};
    static const FaceFeatureParams banko = [] {
        FaceFeatureParams p;
        p.eye_offset_u = 0.171f;  // eyes drawn a touch closer together
                                  // than painted (0.177); glasses frame
                                  // narrows by kGlassesBaseScaleX to match
        // Compact vertical layout against the long-face read (user
        // judgement on the yaw shots): eyes a touch lower, nose and
        // mouth higher, so the mid/lower face reads shorter and
        // smarter without going childish. Painted: eye v 0.637,
        // nose 0.752, mouth 0.850 (eye-mouth span 0.213 v).
        p.eye_center_v = 0.641f;   // ~1.1mm lower
        p.nose_v = 0.744f;         // ~2.1mm higher
        p.mouth_center_v = 0.838f; // ~3.1mm higher; span now 0.197 v
        p.compact_amount = 0.055f; // chin lift ~5mm (see header)
        p.chin_sharp = 0.14f;     // sharp chin from the front (see header)
        p.glasses_shift_y = -0.0007f;  // frame follows the lower eye line
        // Eye redrawn as the dignified ("rin to shita") eye from
        // the CLIP STUDIO reference (clipstudio.net/oekaki/
        // archives/152284, user judgement 2027-01-01), replacing
        // the fox eye. Measured on the reference: the outer corner
        // extends sideways into a sharp point (not flicked up),
        // the upper lash is a thick dark band on a near-straight
        // top line, the iris is ~56% of the opening width with a
        // pale lower crescent, a tall vertical-oval pupil, the
        // round main highlight sits on the outer-upper iris rim,
        // and sparse short lower-lash strokes hang below a faint
        // lower lid. Colours stay Banko ruby. Suihime/generic keep
        // the header defaults.
        p.eye_half_w = 0.082f;
        p.eye_half_h = 0.052f;
        p.iris_radius_u = 0.046f; // iris ~56% of the opening width
        p.eye_top_power = 3.0f;   // near-straight top line, slight arc
        p.lash_scale = 1.75f;     // thick upper-lash band
        p.lash_root_alpha = 1.0f;
        p.lash_tip_drop = 0.32f;
        p.eye_tilt = 0.015f;      // outer corner 0.030 v above inner
        p.wing_reach = 1.22f;     // sharp point extends sideways...
        p.wing_lift = 0.10f;      // ...rather than flicking up
        p.iris_glow = 0.55f;      // pale lower-iris crescent
        p.pupil_scale = 1.25f;    // tall vertical-oval pupil
        p.highlight_side = 0.62f; // main highlight on outer-upper rim
        p.lower_lash = 1.0f;      // sparse short lower-lash strokes
        p.skin[0] = 0.9823f; p.skin[1] = 0.8228f; p.skin[2] = 0.7231f;   // #FDEADD
        // Iris/lash colours sampled from the Mj distributed Banko
        // (Stilus assets/majutsu/keisei/neutral.png): deep ruby iris,
        // subtle top-to-bottom gradient, near-black lash.
        p.iris_top[0] = 0.155f; p.iris_top[1] = 0.006f; p.iris_top[2] = 0.010f;  // ~#6E141B
        p.iris_bottom[0] = 0.480f; p.iris_bottom[1] = 0.028f; p.iris_bottom[2] = 0.027f;  // ~#B6302E
        p.lash[0] = 0.012f; p.lash[1] = 0.0012f; p.lash[2] = 0.0024f;   // ~#1D050A
        p.mouth[0] = 0.8070f; p.mouth[1] = 0.3550f; p.mouth[2] = 0.4620f;  // #E8A1B5 thin pink
        p.nose[0] = 0.6654f; p.nose[1] = 0.2705f; p.nose[2] = 0.2384f;   // #D58E86
        return p;
    }();
    static const FaceFeatureParams suihime = [] {
        FaceFeatureParams p;
        p.eye_half_w = 0.092f;  // painted eye is a touch wider (u .230-.414)
        p.skin[0] = 0.9734f; p.skin[1] = 0.7682f; p.skin[2] = 0.6445f;   // #FCE3D2
        p.iris_top[0] = 0.0630f; p.iris_top[1] = 0.0152f; p.iris_top[2] = 0.0130f;  // #47211E
        p.iris_bottom[0] = 0.3613f; p.iris_bottom[1] = 0.1651f; p.iris_bottom[2] = 0.0782f;  // #A2714F
        p.lash[0] = 0.0685f; p.lash[1] = 0.0232f; p.lash[2] = 0.0144f;   // #4A2A20
        p.mouth[0] = 0.3613f; p.mouth[1] = 0.1022f; p.mouth[2] = 0.0704f;
        p.nose[0] = 0.6308f; p.nose[1] = 0.2542f; p.nose[2] = 0.2159f;
        return p;
    }();
    switch (preset) {
        case FaceFeaturePreset::Banko: return banko;
        case FaceFeaturePreset::Suihime: return suihime;
        case FaceFeaturePreset::Generic: return generic;
    }
    return generic;
}

const std::array<FaceSector, 9>& face_sectors() {
    // Half table (yaw 0..80); mirrored for negative yaw -- the face is
    // assumed left/right symmetric (9 verification shots cover the front
    // 18 sectors). Values are the measured Banko v5 calibration
    // (pose-camera/face-sectors, sector_table.csv): near eye narrows
    // (it stretches 1.60x by yaw 40 uncorrected), far eye widens and
    // shifts toward the nose to stay on visible surface (far/near width
    // ratio >= 0.5 to yaw 30, >= 0.45 at 40, then fades out from 50
    // rather than floating an eye on the silhouette), mouth width is a
    // (1/cos)^0.5 partial compensation capped at 1.55, then released
    // from yaw 60 so the profile mouth closes to a short single line
    // (with mouth_depth_scale flattening the arc) instead of a wide
    // open gap. Width scales act
    // about the eye centre, as in the measured prototype; the shifts
    // carry the inner-corner placement. yaw 0 is the identity.
    // Glasses columns (rot deg / scale x / push in normalized units,
    // ~0.0019 = 3mm on Banko): fitted so the projected lens centres
    // track the SDF eye centres (512px face close-up, lens-eye dx
    // far/near: yaw30 -26.5/-16.0 -> -5.1/+2.9, yaw50 -29.5/-26.3 ->
    // -9.4/+5.3, yaw70 -22.2/-30.3 -> -15.5/+4.4; the far lens keeps a
    // small residual because the far eye itself is fading out there)
    // and checked visually against stronger rotation (16deg at yaw30
    // over-turns the frame) and pure sideways translation (temples
    // leave the ears). From yaw 60 the cheat returns to identity
    // (user judgement on the yaw 60-80 shots: the modelled position
    // reads better in profile); the 50 -> 60 segment interpolates the
    // rotation/scale/push back out smoothly.
    static const std::array<FaceSector, 9> sectors{{
        // yaw  farW  nearW farSh  nearSh  farA  noseA noseSh noseLen mouthW mouthSh mouthA parallax gRot  gScale gPush
        { 0.0f, 1.00f, 1.00f, 0.000f,  0.000f, 1.00f, 1.00f, 0.000f, 1.0f, 1.00f, 0.000f, 1.00f, 0.000f,  0.0f, 1.00f, 0.0000f},
        {10.0f, 1.05f, 0.88f, 0.008f,  0.000f, 1.00f, 1.00f, 0.001f, 1.1f, 1.00f, 0.002f, 1.00f, 0.003f,  2.5f, 0.97f, 0.0003f},
        {20.0f, 1.20f, 0.78f, 0.022f,  0.000f, 1.00f, 0.95f, 0.002f, 1.2f, 1.03f, 0.004f, 1.00f, 0.006f,  5.0f, 0.94f, 0.0006f},
        {30.0f, 1.35f, 0.74f, 0.038f, -0.004f, 1.00f, 0.85f, 0.003f, 1.4f, 1.08f, 0.006f, 1.00f, 0.009f,  7.5f, 0.92f, 0.0009f},
        {40.0f, 1.45f, 0.68f, 0.055f, -0.006f, 1.00f, 0.70f, 0.004f, 1.6f, 1.15f, 0.008f, 1.00f, 0.011f, 10.0f, 0.91f, 0.0013f},
        {50.0f, 1.40f, 0.66f, 0.070f, -0.008f, 0.95f, 0.50f, 0.005f, 1.8f, 1.25f, 0.010f, 1.00f, 0.013f, 12.0f, 0.91f, 0.0016f},
        {60.0f, 1.25f, 0.64f, 0.078f, -0.010f, 0.75f, 0.35f, 0.006f, 2.0f, 1.25f, 0.012f, 0.95f, 0.014f,  0.0f, 1.00f, 0.0000f},
        {70.0f, 1.10f, 0.62f, 0.075f, -0.010f, 0.40f, 0.20f, 0.006f, 2.0f, 1.05f, 0.014f, 0.90f, 0.015f,  0.0f, 1.00f, 0.0000f},
        {80.0f, 1.00f, 0.60f, 0.080f, -0.010f, 0.12f, 0.10f, 0.006f, 2.0f, 0.85f, 0.016f, 0.85f, 0.015f,  0.0f, 1.00f, 0.0000f},
    }};
    return sectors;
}

FaceCorrection face_correction(float yaw_deg) {
    FaceCorrection out;
    out.yaw_deg = yaw_deg;
    const float sign = yaw_deg < 0 ? -1.0f : 1.0f;
    const float ay = std::abs(yaw_deg);
    // Hold the last key past 80; fade the features out toward the back.
    out.fade = 1.0f - smoothstep(85.0f, 100.0f, ay);
    const auto& sectors = face_sectors();
    const float t = std::clamp(ay, 0.0f, 80.0f) / 10.0f;
    const int i0 = std::min(static_cast<int>(t), 7);
    const float f = t - static_cast<float>(i0);
    const FaceSector& a = sectors[static_cast<std::size_t>(i0)];
    const FaceSector& b = sectors[static_cast<std::size_t>(i0) + 1];
    const auto lerp = [f](float x, float y) { return x + (y - x) * f; };
    const float far_w = lerp(a.far_eye_width, b.far_eye_width);
    const float near_w = lerp(a.near_eye_width, b.near_eye_width);
    const float far_shift = lerp(a.far_eye_shift, b.far_eye_shift);
    const float near_shift = lerp(a.near_eye_shift, b.near_eye_shift);
    const float far_alpha = lerp(a.far_eye_alpha, b.far_eye_alpha);
    // Camera on the model's left (+yaw, +X): the u>0.5 eye is near.
    const int near_eye = sign > 0 ? 1 : 0;
    const int far_eye = 1 - near_eye;
    out.eye_width[near_eye] = near_w;
    out.eye_width[far_eye] = far_w;
    // Shifts point toward the camera side: near eye outward, far eye
    // toward the nose -- both are +u when the camera is at +yaw.
    out.eye_shift[near_eye] = sign * near_shift;
    out.eye_shift[far_eye] = sign * far_shift;
    out.eye_alpha[near_eye] = 1.0f;
    out.eye_alpha[far_eye] = far_alpha;
    out.nose_alpha = lerp(a.nose_alpha, b.nose_alpha);
    out.nose_shift = sign * lerp(a.nose_shift, b.nose_shift);
    // Nose line length: the measured nose box is 0.024 v tall; the sector
    // multiplier stretches the drawn segment from a front point to a
    // diagonal line (alpha handles the profile fade).
    out.nose_length = 0.012f * lerp(a.nose_len, b.nose_len);
    out.mouth_width = lerp(a.mouth_width, b.mouth_width);
    out.mouth_shift = sign * lerp(a.mouth_shift, b.mouth_shift);
    out.mouth_alpha = lerp(a.mouth_alpha, b.mouth_alpha);
    // Lips close in profile: the smile arc flattens to one line.
    out.mouth_depth_scale = 1.0f - 0.78f * smoothstep(45.0f, 80.0f, ay);
    out.iris_parallax = sign * lerp(a.iris_parallax, b.iris_parallax);
    // Glasses cheat: rotation/shift sign with the camera side, scale and
    // push are magnitudes. All of it fades with the feature set so the
    // back of the head keeps the modelled glasses position.
    out.glasses_rot_deg = sign * lerp(a.glasses_rot_deg, b.glasses_rot_deg) * out.fade;
    out.glasses_scale_x = 1.0f + (lerp(a.glasses_scale_x, b.glasses_scale_x)
                                      * kGlassesBaseScaleX - 1.0f)
                                     * out.fade;
    out.glasses_shift_x = 0.0f;  // rotation about the ear pivot carries
                                 // the frame sideways; no extra shift
    out.glasses_push_z = lerp(a.glasses_push, b.glasses_push) * out.fade;
    // Chin sharpening is a front-only read: full to |yaw| 20, gone by
    // 50 so diagonal/profile silhouettes keep the modelled jaw.
    out.chin_front = 1.0f - smoothstep(20.0f, 50.0f, ay);
    return out;
}

std::array<float, 3> glasses_transform(const std::array<float, 3>& point,
                                       const std::array<float, 3>& pivot,
                                       const FaceCorrection& c) {
    const float rad = c.glasses_rot_deg * 3.14159265f / 180.0f;
    const float cs = std::cos(rad), sn = std::sin(rad);
    const float x = (point[0] - pivot[0]) * c.glasses_scale_x;
    const float z = point[2] - pivot[2];
    return {pivot[0] + x * cs + z * sn + c.glasses_shift_x,
            point[1] + c.glasses_shift_y,
            pivot[2] - x * sn + z * cs + c.glasses_push_z};
}

std::array<float, 3> glasses_rotate_direction(const std::array<float, 3>& dir,
                                              const FaceCorrection& c) {
    const float rad = c.glasses_rot_deg * 3.14159265f / 180.0f;
    const float cs = std::cos(rad), sn = std::sin(rad);
    return {dir[0] * cs + dir[2] * sn, dir[1], -dir[0] * sn + dir[2] * cs};
}

float face_compact_offset_y(float y, const FaceFeatureParams& p,
                            const FaceCorrection& c) {
    if (p.compact_amount <= 0.0f || c.fade <= 0.0f) return 0.0f;
    const float span = 0.057f;  // eye line to chin, normalized (Banko)
    const float t = (p.compact_eye_y - y) / span;
    if (t <= 0.0f) return 0.0f;
    // Full lift at the chin (t=1), easing in below the eye line and
    // back out into the neck (t=1.45) so the collar junction holds.
    const float window = smoothstep(0.0f, 0.25f, t)
                       * (1.0f - smoothstep(1.0f, 1.45f, t));
    return p.compact_amount * (p.compact_eye_y - y) * window * c.fade;
}

std::array<float, 3> face_chin_sharp_transform(
    const std::array<float, 3>& point, const FaceFeatureParams& p,
    const FaceCorrection& c) {
    if (p.chin_sharp <= 0.0f || c.chin_front <= 0.0f || c.fade <= 0.0f)
        return point;
    const float span = 0.057f;  // eye line to chin, normalized (Banko)
    const float t = (p.compact_eye_y - point[1]) / span;
    if (t <= 0.30f) return point;
    // Jaw window: in below the mouth, easing slightly at the very tip
    // (the tip itself is handled by the drop below).
    const float window = smoothstep(0.35f, 0.80f, t)
                       * (1.0f - 0.30f * smoothstep(0.95f, 1.10f, t));
    const float side = smoothstep(0.004f, 0.020f, std::abs(point[0]));
    const float frontness = smoothstep(-0.010f, 0.030f, point[2]);
    std::array<float, 3> out = point;
    out[0] *= 1.0f - p.chin_sharp * window * c.chin_front * side
                         * (0.35f + 0.65f * frontness);
    // Chin tip: centre-front vertices near the tip drop a touch so
    // the point reads, instead of only narrowing into a flat edge.
    const float tip = (1.0f - smoothstep(0.0f, 0.012f, std::abs(point[0])))
                    * smoothstep(0.88f, 1.0f, t) * frontness;
    out[1] -= p.chin_sharp * 0.013f * tip * c.chin_front;
    return out;
}

float sd_ellipse(float px, float py, float rx, float ry) {
    // iq's ellipse distance approximation.
    const float ax = std::abs(px), ay = std::abs(py);
    const float k1 = std::sqrt((ax / rx) * (ax / rx) + (ay / ry) * (ay / ry));
    const float k2 = std::sqrt((ax / (rx * rx)) * (ax / (rx * rx))
                               + (ay / (ry * ry)) * (ay / (ry * ry)));
    if (k2 <= 1e-9f) return -std::min(rx, ry);
    return k1 * (k1 - 1.0f) / k2;
}

float sd_segment(float px, float py, float ax, float ay, float bx, float by) {
    const float pax = px - ax, pay = py - ay;
    const float bax = bx - ax, bay = by - ay;
    const float h = clamp01((pax * bax + pay * bay)
                            / std::max(bax * bax + bay * bay, 1e-12f));
    const float dx = pax - bax * h, dy = pay - bay * h;
    return std::sqrt(dx * dx + dy * dy);
}

float sd_mouth_arc(float px, float py, float half_w, float depth) {
    const float x = std::clamp(px, -half_w, half_w);
    const float curve_y = depth * (1.0f - (x / half_w) * (x / half_w));
    const float slope = -2.0f * depth * x / (half_w * half_w);
    const float d_curve = std::abs(py - curve_y) / std::sqrt(1.0f + slope * slope);
    if (std::abs(px) <= half_w) return d_curve;
    const float ex = px - x, ey = py - 0.0f;  // arc ends sit at y = 0
    return std::sqrt(ex * ex + ey * ey);
}

std::array<float, 2> hair_strand(float u, float v) {
    const float drift = 0.35f * std::sin(6.2831853f * 3.0f * u + v * 6.0f)
                      + 0.18f * std::sin(6.2831853f * 7.0f * u - v * 11.0f);
    const float phase = u * 36.0f + drift;
    const float sid = std::floor(phase);
    const float p = phase - sid;
    const float h_raw = sid * 0.7548776662f + 0.318309886f;
    const float h = h_raw - std::floor(h_raw);
    const float groove_d = std::min(p, 1.0f - p);
    const float groove = std::exp(-(groove_d / 0.075f) * (groove_d / 0.075f));
    const float centre = std::exp(-((p - 0.5f) / 0.20f) * ((p - 0.5f) / 0.20f));
    const float strength = 0.55f + 0.45f * smoothstep(0.05f, 0.35f, v);
    const float brightness = 1.0f + ((h - 0.5f) * 0.07f + centre * 0.05f) * strength;
    return {brightness, groove * 0.27f * strength};
}

namespace {

// Eye geometry shared by shade + displacement. side: -1 = u<0.5 eye,
// +1 = u>0.5 eye. Width scales about the (shifted) centre, matching the
// measured calibration prototype the sector table came from.
struct EyeGeom {
    float cx, cy, rx, ry;
};

EyeGeom eye_geom(int eye, const FaceFeatureParams& p, const FaceCorrection& c) {
    const float side = eye == 0 ? -1.0f : 1.0f;
    const float rx = p.eye_half_w * c.eye_width[eye];
    const float cx = 0.5f + side * p.eye_offset_u + c.eye_shift[eye];
    return {cx, p.eye_center_v, rx, p.eye_half_h};
}

constexpr float kAa = 0.0015f;  // SDF antialiasing band, UV units

// Upturned (tsurime) eye opening (Mj distributed Banko: almond whose
// outer corner sits clearly above the inner corner; the Banko preset
// pushes it further into a fox eye). The ellipse is warped before
// evaluation: the centre line shears up toward the outer corner by
// eye_tilt v per half width (default 0.013, so the outer corner is
// 0.026 v above the inner, about a 10-degree tilt in UV; Banko 0.020
// for 0.040 v, ~15 degrees; the earlier 0.004 read as round/droopy
// against the Mj reference) and the top half is barely compressed
// (x1.05); the Banko preset also raises the top half to a
// superellipse (eye_top_power 3.6) so the eyeliner top edge reads
// straighter. Everything inside the eye (iris, pupil, highlights,
// lid shadow, tear line, lash gates) is evaluated in the same sheared
// frame via eye_tilt_offset() so the contents follow the tilt instead
// of staying level inside a tilted opening. side: -1 = u<0.5 eye,
// +1 = u>0.5 eye.
float eye_tilt_offset(float qx, float rx, float side, float tilt) {
    return tilt * std::clamp(side * qx / rx, -1.3f, 1.3f);
}
float sd_eye_opening(float qx, float qy, float rx, float ry, float side,
                     float top_power = 2.0f, float tilt = 0.013f) {
    float y = qy + eye_tilt_offset(qx, rx, side, tilt);
    y *= y < 0.0f ? 1.05f : 0.98f;
    if (y >= 0.0f || top_power == 2.0f) return sd_ellipse(qx, y, rx, ry);
    // Superellipse top half (|x/rx|^p + |y/ry|^p = 1, p > 2): the top
    // edge stays near its peak across the middle and drops sharply at
    // the corners, so the eyeliner reads straighter than an ellipse
    // arc. Distance is f / |grad f|, exact on the boundary.
    const float a = std::abs(qx) / rx, b = std::abs(y) / ry;
    const float f = std::pow(a, top_power) + std::pow(b, top_power) - 1.0f;
    const float gx = top_power * std::pow(a, top_power - 1.0f) / rx;
    const float gy = top_power * std::pow(b, top_power - 1.0f) / ry;
    const float grad = std::sqrt(gx * gx + gy * gy);
    if (grad <= 1e-9f) return -ry;
    return f / grad;
}
// Height of the opening's top edge at |x| = t * rx, as a fraction of
// ry (before the 1.05 top compression): the wing segment endpoints
// ride this so the flick continues the eyeliner line.
float eye_top_edge(float t, float top_power) {
    return std::pow(std::max(1.0f - std::pow(t, top_power), 0.0f),
                    1.0f / top_power);
}

// Segment with radius tapering r0 -> r1 (lash wing flick). t_out, when
// given, receives the position along the segment (0 at a, 1 at b) so
// the wing alpha can fade toward the tip.
float sd_tapered_segment(float px, float py, float ax, float ay, float bx,
                         float by, float r0, float r1, float* t_out = nullptr) {
    const float vx = bx - ax, vy = by - ay;
    const float t = clamp01(((px - ax) * vx + (py - ay) * vy)
                            / std::max(vx * vx + vy * vy, 1e-12f));
    if (t_out) *t_out = t;
    const float dx = px - (ax + vx * t), dy = py - (ay + vy * t);
    return std::sqrt(dx * dx + dy * dy) - (r0 + (r1 - r0) * t);
}

} // namespace

std::array<float, 3> face_feature_shade(float u, float v,
                                        const std::array<float, 3>& texel,
                                        const std::array<float, 3>& skin,
                                        const FaceFeatureParams& p,
                                        const FaceCorrection& c, float front) {
    if (c.fade * front <= 0.0f) return texel;
    // --- mask painted features back to skin -------------------------------
    float mask = 0.0f;
    EyeGeom eyes[2] = {eye_geom(0, p, c), eye_geom(1, p, c)};
    for (const auto& e : eyes) {
        const float d = sd_ellipse(u - e.cx, v - (e.cy - 0.004f),
                                   e.rx * 1.18f + 0.004f, e.ry * 1.30f + 0.004f);
        mask = std::max(mask, smoothstep(0.004f, -0.004f, d));
    }
    {
        const float d = sd_ellipse(u - (0.5f + c.nose_shift * 0.6f),
                                   v - p.nose_v, 0.017f, 0.030f);
        mask = std::max(mask, smoothstep(0.004f, -0.004f, d));
        const float dm = sd_ellipse(u - (0.5f + c.mouth_shift),
                                    v - (p.mouth_center_v + p.mouth_depth * 0.5f),
                                    p.mouth_half_w * c.mouth_width + 0.012f, 0.026f);
        mask = std::max(mask, smoothstep(0.004f, -0.004f, dm));
    }
    const float fade = c.fade * clamp01(front);
    std::array<float, 3> col = mix3(texel, skin, mask * fade);

    // --- eyes -------------------------------------------------------------
    // Shape and touch follow the Mj distributed Banko (the interim
    // model in LUDIARS/Majyuyo, Stilus keisei: eyeball meshes with a
    // ruby iris picture, lash geometry): round tall opening, iris
    // about half the opening width with sclera visible both sides,
    // deep ruby with a subtle gradient and only a faint lower glow,
    // large vertical-oval pupil, round white main highlight upper-
    // inner plus a tiny lower one, near-black upper lash heavy at the
    // outer corner without a long wing, thin faint lower lid.
    // Wet look and lash translucency follow the painted texture eye
    // (model/tex.html eye()/eyeHi(), the earlier texture work): sclera
    // vertical gradient #FFF9F6 -> #F6E0D8, translucent eyelid shadow
    // (rgba(80,40,70,.34) fading down), a soft radial glow low in the
    // iris (rgba(255,214,205,.38)), a bright tear line along the lower
    // lid edge, highlights at alpha .95/.8 with a soft halo instead of
    // hard discs, and lashes in the soft dark #5A2A3E (params.lash)
    // with alpha graded root -> tip and along the wing so skin and
    // sclera show through the tips; lower lid alpha .55, crease .32,
    // as painted.
    const float sclera_top[3] = {1.000f, 0.949f, 0.922f};     // #FFF9F6
    const float sclera_bottom[3] = {0.900f, 0.800f, 0.770f};  // near-white
    const float lid_shadow[3] = {0.080f, 0.021f, 0.061f};     // rgb(80,40,70)
    const float wet_glow[3] = {1.000f, 0.673f, 0.616f};       // rgb(255,214,205)
    const float tear_line[3] = {1.000f, 0.871f, 0.791f};      // warm white
    for (int i = 0; i < 2; ++i) {
        const EyeGeom& e = eyes[i];
        const float alpha = fade * c.eye_alpha[i];
        if (alpha <= 0.0f) continue;
        const float side = i == 0 ? -1.0f : 1.0f;
        const float qx = u - e.cx, qy = v - e.cy;
        // Sheared frame: qy_w is the height above the tilted centre
        // line, so gradients/gates inside the eye follow the tsurime
        // tilt (outer corner up, inner corner down).
        const float tilt = eye_tilt_offset(qx, e.rx, side, p.eye_tilt);
        const float qy_w = qy + tilt;
        const float d_open = sd_eye_opening(qx, qy, e.rx, e.ry, side, p.eye_top_power,
                                            p.eye_tilt);
        const float inside = smoothstep(kAa, -kAa, d_open);
        // Faint crease arc above the opening, fading at the corners.
        {
            const float d_crease = std::abs(sd_eye_opening(
                                       qx, qy + 0.003f, e.rx * 0.90f,
                                       e.ry * 1.20f, side, p.eye_top_power,
                                       p.eye_tilt))
                                 - 0.0011f;
            const float crease = smoothstep(kAa, -kAa, d_crease)
                               * smoothstep(0.0f, -0.016f, qy_w)
                               * (1.0f - smoothstep(0.55f, 0.95f,
                                                    std::abs(qx) / e.rx));
            const float crease_col[3] = {
                p.lash[0] + (skin[0] - p.lash[0]) * 0.55f,
                p.lash[1] + (skin[1] - p.lash[1]) * 0.55f,
                p.lash[2] + (skin[2] - p.lash[2]) * 0.55f};
            col = over(col, crease_col, crease * 0.32f * alpha);
        }
        // Sclera: wet vertical gradient, bright at the top warming
        // toward the lower lid (painted #FFF9F6 -> #F6E0D8). The
        // translucent eyelid shadow is laid over sclera and iris
        // together below, as in the texture.
        const float sclera_t = clamp01(0.5f + qy_w / (2.0f * e.ry));
        const std::array<float, 3> sclera = mix3(
            {sclera_top[0], sclera_top[1], sclera_top[2]},
            {sclera_bottom[0], sclera_bottom[1], sclera_bottom[2]}, sclera_t);
        col = over(col, sclera.data(), inside * alpha);
        // Iris: large ellipse clipped by the opening (the centre sits
        // low so the upper lid cuts it, as in the reference), slid
        // toward the camera by the parallax term.
        const float icx = e.cx + c.iris_parallax;
        const float icy = e.cy + 0.006f;
        const float irx = p.iris_radius_u * std::sqrt(c.eye_width[i]);
        const float iry = p.iris_radius_u * 1.19f;
        const float d_iris = sd_ellipse(u - icx, v - icy + tilt, irx, iry);
        const float iris_alpha = inside * smoothstep(kAa, -kAa, d_iris) * alpha;
        if (iris_alpha > 0.0f) {
            // Vertical gradient, reference touch: deep dark at the top
            // (under the lid shadow), opening into the saturated bottom
            // colour through the middle, then a bright glowing band
            // low in the iris that eases off at the very bottom edge.
            const float t = clamp01((v + tilt - (icy - iry)) / (2.0f * iry));
            std::array<float, 3> iris = mix3(
                {p.iris_top[0], p.iris_top[1], p.iris_top[2]},
                {p.iris_bottom[0], p.iris_bottom[1], p.iris_bottom[2]},
                smoothstep(0.12f, 0.72f, t));
            const float glow = smoothstep(0.58f, 0.88f, t)
                             * (1.0f - 0.35f * smoothstep(0.92f, 1.0f, t));
            const float glow_col[3] = {
                std::min(p.iris_bottom[0] * 1.35f + 0.28f, 1.0f),
                std::min(p.iris_bottom[1] * 2.2f + 0.16f, 1.0f),
                std::min(p.iris_bottom[2] * 1.9f + 0.20f, 1.0f)};
            iris = mix3(iris, {glow_col[0], glow_col[1], glow_col[2]},
                        glow * p.iris_glow);
            // Dark limbal rim around the whole iris edge. (The eyelid
            // shadow is the translucent overlay below, shared with the
            // sclera, instead of a multiplicative darkening here.)
            const float rim = 0.30f + 0.70f * smoothstep(0.0f, -0.012f, d_iris);
            const float iris_col[3] = {iris[0] * rim, iris[1] * rim,
                                       iris[2] * rim};
            col = over(col, iris_col, iris_alpha);
        }
        // Wet glow: soft radial light low in the eye, translucent over
        // iris and sclera (painted rgba(255,214,205,.38) radial).
        {
            const float gd = std::hypot(u - icx, v + tilt - (icy + iry * 0.80f))
                           / (iry * 0.85f);
            const float fall = clamp01(1.0f - gd);
            const float soft = fall * fall * (3.0f - 2.0f * fall);
            col = over(col, wet_glow, 0.20f * soft * inside * alpha);
        }
        // Translucent eyelid shadow over the top of sclera and iris
        // (painted rgba(80,40,70,.34) gradient fading down).
        col = over(col, lid_shadow,
                   0.18f * smoothstep(0.010f, -0.030f, qy_w) * inside * alpha);
        if (iris_alpha > 0.0f) {
            // Pupil: small and near-black.
            const float d_pupil = sd_ellipse(u - icx, v - icy + tilt,
                                         irx * 0.30f * p.pupil_scale,
                                         iry * 0.40f * p.pupil_scale);
            const float pupil[3] = {p.iris_top[0] * 0.18f, p.iris_top[1] * 0.18f,
                                    p.iris_top[2] * 0.18f};
            col = over(col, pupil,
                       iris_alpha * smoothstep(kAa, -kAa, d_pupil));
            // Highlights: strong white main light toward the inner side
            // at mid height, small auxiliary low on the outer side
            // (reference placement), at the painted alpha .95/.8 with
            // a soft halo so the edge melts into the iris instead of
            // reading as a hard disc (the wet look).
            const float white[3] = {1.0f, 1.0f, 1.0f};
            const auto highlight = [&](float hx, float hy, float r, float a) {
                const float dist = std::hypot(u - hx, (v + tilt - hy) * 0.83f);
                const float core = smoothstep(kAa, -kAa, dist - r);
                const float halo = std::exp(-(dist / (r * 1.6f))
                                            * (dist / (r * 1.6f)));
                return iris_alpha * clamp01(core * a + halo * a * 0.18f);
            };
            col = over(col, white,
                       highlight(icx + side * irx * p.highlight_side,
                                 icy - 0.014f, 0.010f, 0.95f));
            col = over(col, white,
                       highlight(icx - side * (p.highlight_side >= 0.0f
                                                   ? 0.012f : -0.012f),
                                 icy + 0.022f, 0.0035f, 0.80f));
        }
        // Tear line: bright wet band where the lower lid meets the
        // eyeball, strongest under the iris and fading at the corners.
        {
            const float band = std::exp(-((d_open + 0.0035f) / 0.0028f)
                                        * ((d_open + 0.0035f) / 0.0028f));
            const float tear = band * smoothstep(0.25f, 0.65f, qy_w / e.ry)
                             * (1.0f - smoothstep(0.75f, 1.05f,
                                                  std::abs(qx) / e.rx));
            col = over(col, tear_line, 0.55f * tear * inside * alpha);
        }
        // Lower lid line: thin, at the painted alpha .55 in a lid tone
        // between lash and skin, so it reads as a translucent line
        // over the skin rather than a drawn stroke.
        const float lower = smoothstep(0.0008f, -0.0008f, d_open)
                          * smoothstep(-0.004f, -0.0015f, d_open)
                          * smoothstep(e.ry * 0.30f, e.ry * 0.65f, qy_w);
        const float lower_col[3] = {p.lash[0] + (skin[0] - p.lash[0]) * 0.45f,
                                    p.lash[1] + (skin[1] - p.lash[1]) * 0.45f,
                                    p.lash[2] + (skin[2] - p.lash[2]) * 0.45f};
        col = over(col, lower_col, lower * 0.55f * alpha);
        // Sparse short lower-lash strokes hanging below the lower
        // lid (dignified-eye reference; strength per preset, 0 =
        // none): a stripe gate in qx, windowed under the iris.
        if (p.lower_lash > 0.0f) {
            const float stripe = smoothstep(
                0.72f, 0.95f, 0.5f + 0.5f * std::sin(qx * 260.0f));
            const float strokes = stripe
                * smoothstep(e.ry * 0.75f, e.ry * 0.95f, qy_w)
                * (1.0f - smoothstep(e.ry * 1.00f, e.ry * 1.25f, qy_w))
                * (1.0f - smoothstep(0.55f, 0.85f, std::abs(qx) / e.rx));
            col = over(col, p.lash, strokes * 0.35f * p.lower_lash * alpha);
        }
        // Upper lash: thick band in the soft dark lash colour, thin at
        // the inner corner, heavy through the outer third, plus a
        // tapered wing flick at the outer corner. Alpha is graded as
        // painted: dense at the root (opening edge), translucent at
        // the tips, and fading along the wing, so skin and sclera
        // show through instead of a solid black band.
        const float corner_t = std::clamp(side * qx / e.rx, -1.0f, 1.0f);
        const float lash_t = (0.003f
                           + 0.004f * smoothstep(-0.9f, 0.7f, corner_t)
                           + 0.003f * clamp01(-qy_w / e.ry)) * p.lash_scale;
        const float upper = smoothstep(0.002f, -0.001f, d_open)
                          * smoothstep(-lash_t - 0.003f, -lash_t + 0.002f, d_open)
                          * smoothstep(0.010f, -0.012f, qy_w);
        const float lash_depth = clamp01(-d_open / std::max(lash_t, 1e-4f));
        const float upper_alpha = upper
            * (p.lash_root_alpha
               - p.lash_tip_drop * smoothstep(0.30f, 1.0f, lash_depth))
            * (0.78f + 0.22f * smoothstep(-1.0f, 0.4f, corner_t));
        float wing_t = 0.0f;
        // Wing endpoints ride the (possibly straightened) top edge so
        // the flick continues the eyeliner line; root radius scales
        // with the lash band, the tip stays fine and translucent.
        const float wing_y0 = eye_top_edge(0.72f, p.eye_top_power) / 1.05f
                            + 0.04f;
        const float d_wing = sd_tapered_segment(
            u, v, e.cx + side * e.rx * 0.72f,
            e.cy - e.ry * wing_y0 - p.eye_tilt * 0.72f,
            e.cx + side * e.rx * p.wing_reach,
            e.cy - e.ry * (wing_y0 + p.wing_lift)
                - p.eye_tilt * p.wing_reach,
            0.0045f * p.lash_scale, 0.0008f, &wing_t);
        const float wing_alpha = smoothstep(kAa, -kAa, d_wing)
            * ((p.lash_root_alpha - 0.02f)
               - 0.60f * smoothstep(0.25f, 1.0f, wing_t));
        col = over(col, p.lash, std::max(upper_alpha, wing_alpha) * alpha);
    }

    // --- nose -------------------------------------------------------------
    {
        const float d = sd_segment(u, v, 0.5f + c.nose_shift * 0.35f,
                                   p.nose_v - c.nose_length,
                                   0.5f + c.nose_shift, p.nose_v + 0.006f);
        col = over(col, p.nose,
                   c.nose_alpha * fade * smoothstep(0.0035f, 0.0008f, d));
    }

    // --- mouth ------------------------------------------------------------
    {
        const float mx = u - (0.5f + c.mouth_shift);
        const float hw = p.mouth_half_w * c.mouth_width;
        const float d = sd_mouth_arc(mx, v - p.mouth_center_v, hw,
                                     p.mouth_depth * c.mouth_depth_scale);
        const float taper = 1.0f - 0.5f * smoothstep(0.80f, 1.0f, std::abs(mx) / hw);
        col = over(col, p.mouth,
                   c.mouth_alpha * fade * taper * smoothstep(0.0032f, 0.0012f, d));
    }
    return col;
}

float face_displacement(float u, float v, const FaceFeatureParams& p,
                        const FaceCorrection& c, float front) {
    if (c.fade * front <= 0.0f) return 0.0f;
    float h = 0.0f;
    for (int i = 0; i < 2; ++i) {
        const EyeGeom e = eye_geom(i, p, c);
        const float side = i == 0 ? -1.0f : 1.0f;
        const float d_open = sd_eye_opening(u - e.cx, v - e.cy, e.rx, e.ry, side,
                                            p.eye_top_power, p.eye_tilt);
        // Eyelid bulge ring around the opening; slight recess over the iris.
        const float ring = std::exp(-(d_open / 0.012f) * (d_open / 0.012f));
        h += 0.0016f * ring * c.eye_alpha[i];
        const float icx = e.cx + c.iris_parallax;
        const float d_iris = sd_ellipse(
            u - icx, v - (e.cy + 0.006f) + eye_tilt_offset(u - e.cx, e.rx, side, p.eye_tilt),
            p.iris_radius_u, p.iris_radius_u * 1.19f);
        h -= 0.0007f * smoothstep(0.004f, -0.004f, d_iris) * c.eye_alpha[i];
    }
    // Nose-bridge ridge along the centre line, brow to nose tip.
    {
        const float du = (u - (0.5f + c.nose_shift * 0.5f)) / 0.014f;
        const float window = smoothstep(p.nose_v - 0.17f, p.nose_v - 0.06f, v)
                           * smoothstep(p.nose_v + 0.03f, p.nose_v - 0.01f, v);
        h += 0.0024f * std::exp(-du * du) * window * (0.4f + 0.6f * c.nose_alpha);
    }
    // Mouth lift.
    {
        const float d = sd_mouth_arc(u - (0.5f + c.mouth_shift),
                                     v - p.mouth_center_v,
                                     p.mouth_half_w * c.mouth_width,
                                     p.mouth_depth * c.mouth_depth_scale);
        h += 0.0006f * std::exp(-(d / 0.010f) * (d / 0.010f)) * c.mouth_alpha;
    }
    return h * c.fade * clamp01(front);
}

float face_tess_level(float u_min, float u_max, float v_min, float v_max,
                      const FaceFeatureParams& p) {
    const float band_u0 = 0.5f - p.eye_offset_u - p.eye_half_w * 1.5f;
    const float band_u1 = 0.5f + p.eye_offset_u + p.eye_half_w * 1.5f;
    const float band_v0 = p.eye_center_v - p.eye_half_h * 1.8f;
    const float band_v1 = p.mouth_center_v + 0.06f;
    if (u_max < band_u0 || u_min > band_u1 || v_max < band_v0 || v_min > band_v1)
        return 1.0f;
    const float span = std::max(u_max - u_min, v_max - v_min);
    return std::clamp(span / 0.004f, 2.0f, 12.0f);
}

} // namespace ergo::studio::plugins::asset_import
