#include "ergo/figure/figure_frame.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace ergo::figure {
namespace {

constexpr float kRad = 3.14159265358979323846f / 180.0f;
constexpr float kLineHeight = 900.0f;  // 輪郭線の太さの基準になる画面の高さ

void put(std::uint8_t* block, std::uint32_t offset, const void* v, std::size_t bytes) { std::memcpy(block + offset, v, bytes); }

/// 線形の 3x3 を、 列ごとに 16 バイトで置く (std140)。
void put_normal(std::uint8_t* block, std::uint32_t offset, const Mat4& model_view) {
    const Mat4 inv = inverse(model_view);
    for (int c = 0; c < 3; ++c) {
        const float col[3] = {inv[c], inv[4 + c], inv[8 + c]};  // 転置
        put(block, offset + c * 16u, col, 12);
    }
}

/// モデルから見た、 骨の向きを抜いた視線の角度 [度]。
void view_angles(const Mat4& bone, const FigureFrame& f, float& yaw, float& pitch) {
    const Mat4 to_view_inverse = inverse(f.view);
    Vec3 d;
    if (f.orthographic) d = {to_view_inverse[8], to_view_inverse[9], to_view_inverse[10]};
    else d = {f.eye[0] - bone[12], f.eye[1] - bone[13], f.eye[2] - bone[14]};
    // 拡大の入った行列でも回転だけを使う
    Vec3 local{0, 0, 0};
    for (int c = 0; c < 3; ++c) {
        const Vec3 axis = normalize({bone[c * 4], bone[c * 4 + 1], bone[c * 4 + 2]});
        local[c] = axis[0] * d[0] + axis[1] * d[1] + axis[2] * d[2];
    }
    local = normalize(local);
    yaw   = std::atan2(local[0], local[2]) / kRad;
    pitch = std::asin(std::clamp(local[1], -1.0f, 1.0f)) / kRad;
}

}  // namespace

FigureFrame begin_frame(const Figure& figure, const FigureView& v) {
    FigureFrame f;
    f.view = v.view;
    f.placement = v.placement;
    f.projection = v.projection;
    for (int c = 0; c < 4; ++c) {
        f.projection[c * 4 + 1] = -v.projection[c * 4 + 1];
        f.projection[c * 4 + 2] = 2 * v.projection[c * 4 + 2] - v.projection[c * 4 + 3];
    }
    f.orthographic = v.projection[11] == 0;
    f.width = std::max(1u, v.width);
    f.height = std::max(1u, v.height);
    f.pixel_scale = v.pixel_scale;
    f.time = v.time;
    f.line_scale = std::max(1.0f, static_cast<float>(f.height) / kLineHeight);

    const Mat4 camera = inverse(v.view);
    f.eye = {camera[12], camera[13], camera[14]};

    const FigureLight& l = figure.light;
    if (v.light) {
        f.light = normalize(*v.light);
    } else {
        // カメラに付いて回る光: 向きの基準を、 カメラの後ろ向き (水平) にそろえる
        const float turn = l.follow_camera ? std::atan2(camera[8], camera[10]) : 0.0f;
        const float yaw = l.yaw * kRad + turn, pitch = l.pitch * kRad;
        f.light = {std::sin(yaw) * std::cos(pitch), std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
    }
    f.light_view = normalize(transform_dir(v.view, f.light));

    const Vec3 target = transform_point(v.placement, l.target);
    const Vec3 from = {target[0] + f.light[0] * l.distance, target[1] + f.light[1] * l.distance, target[2] + f.light[2] * l.distance};
    Mat4 ortho = mat4_identity();
    ortho[0] = 2 / (l.box[1] - l.box[0]);
    ortho[5] = 2 / (l.box[3] - l.box[2]);
    ortho[10] = -2 / (l.box[5] - l.box[4]);
    ortho[12] = -(l.box[1] + l.box[0]) / (l.box[1] - l.box[0]);
    ortho[13] = -(l.box[3] + l.box[2]) / (l.box[3] - l.box[2]);
    ortho[14] = -(l.box[5] + l.box[4]) / (l.box[5] - l.box[4]);
    f.shadow_projection = mul(ortho, look_at(from, target, {0, 1, 0}));
    const Mat4 half = {0.5f, 0, 0, 0, 0, 0.5f, 0, 0, 0, 0, 0.5f, 0, 0.5f, 0.5f, 0.5f, 1};
    f.shadow_lookup = mul(half, f.shadow_projection);
    return f;
}

void fill_values(const Figure& figure, const FigureDraw& draw, const FigureFrame& f, std::uint8_t* out) {
    const FigureProgram& p = figure.programs[draw.program];
    std::memcpy(out, figure.bin.data() + draw.values_offset, p.block_size);
    const Mat4 model = mul(f.placement, draw.model), model_view = mul(f.view, model);
    for (const FigureSlot& s : p.slots) {
        switch (s.value) {
            case FigureValue::Model:       put(out, s.offset, model.data(), 64); break;
            case FigureValue::ModelView:   put(out, s.offset, model_view.data(), 64); break;
            case FigureValue::Projection:  put(out, s.offset, f.projection.data(), 64); break;
            case FigureValue::View:        put(out, s.offset, f.view.data(), 64); break;
            case FigureValue::Normal:      put_normal(out, s.offset, model_view); break;
            case FigureValue::Eye:         put(out, s.offset, f.eye.data(), 12); break;
            case FigureValue::Ortho: { const std::uint32_t on = f.orthographic ? 1 : 0; put(out, s.offset, &on, 4); break; }
            case FigureValue::Bind:        break;  // ファイルの値か、 表の値のまま
            case FigureValue::BindInverse: { const Mat4 inv = inverse(model); put(out, s.offset, inv.data(), 64); break; }
            case FigureValue::Target: {
                const float size[4] = {static_cast<float>(f.width), static_cast<float>(f.height), 1.0f / f.width, 1.0f / f.height};
                put(out, s.offset, size, s.count >= 4 ? 16 : 8);
                break;
            }
            case FigureValue::Light:       put(out, s.offset, f.light.data(), 12); break;
            case FigureValue::LightView:   put(out, s.offset, f.light_view.data(), 12); break;
            case FigureValue::Shadow:      put(out, s.offset, f.shadow_lookup.data(), 64); break;
            case FigureValue::Pixel:       put(out, s.offset, &f.pixel_scale, 4); break;
            case FigureValue::Time:        put(out, s.offset, &f.time, 4); break;
        }
    }
    for (const FigureScaled& q : draw.scaled) {
        const float v = q.value * f.line_scale;
        put(out, q.offset, &v, 4);
    }
}

void apply_tables(const Figure& figure, const FigurePose& pose, const FigureFrame& f, const std::vector<std::uint8_t*>& blocks) {
    for (const FigureTable& t : figure.tables) {
        float x = 0, y = 0;
        if (t.axis == FigureTable::Axis::View) view_angles(mul(f.placement, pose.bones[t.bone]), f, x, y);
        else x = std::atan2(f.light[0], f.light[2]) / kRad;
        const auto place = [](float v, float a, float b, std::uint32_t n, std::uint32_t& i, float& k) {
            const float p = n > 1 ? std::clamp((v - a) / (b - a), 0.0f, 1.0f) * static_cast<float>(n - 1) : 0.0f;
            i = std::min(static_cast<std::uint32_t>(p), n > 1 ? n - 2 : 0u);
            k = n > 1 ? p - static_cast<float>(i) : 0.0f;
        };
        std::uint32_t ix, iy;
        float kx, ky;
        place(x, t.x0, t.x1, t.nx, ix, kx);
        place(y, t.y0, t.y1, t.ny, iy, ky);
        const std::uint32_t jx = std::min(ix + 1, t.nx - 1), jy = std::min(iy + 1, t.ny - 1);
        const auto row = [&](std::uint32_t i, std::uint32_t j) { return figure.bin.data() + t.offset + (std::size_t(j) * t.nx + i) * t.width * 4; };
        const std::uint8_t *a = row(ix, iy), *b = row(jx, iy), *c = row(ix, jy), *d = row(jx, jy);
        std::size_t at = 0;
        for (const auto& target : t.targets)
            for (const std::uint32_t o : target.offsets) {
                float v[4];
                std::memcpy(&v[0], a + at, 4); std::memcpy(&v[1], b + at, 4);
                std::memcpy(&v[2], c + at, 4); std::memcpy(&v[3], d + at, 4);
                at += 4;
                const float r = (v[0] * (1 - kx) + v[1] * kx) * (1 - ky) + (v[2] * (1 - kx) + v[3] * kx) * ky;
                if (blocks[target.draw]) put(blocks[target.draw], o, &r, 4);
            }
    }
}

bool figure_camera(const Figure& figure, float aspect, Mat4& view, Mat4& projection) {
    const FigureCamera& c = figure.camera;
    if (!c.valid || !(aspect > 0)) return false;
    const float y = c.yaw * kRad, p = c.pitch * kRad, r = c.roll * kRad;
    const Vec3 back = {std::sin(y) * std::cos(p), std::sin(p), std::cos(y) * std::cos(p)};
    const Vec3 right0 = {std::cos(y), 0, -std::sin(y)}, up0 = {-std::sin(y) * std::sin(p), std::cos(p), -std::cos(y) * std::sin(p)};
    Vec3 right, up;
    for (int i = 0; i < 3; ++i) {
        right[i] = right0[i] * std::cos(r) + up0[i] * std::sin(r);
        up[i]    = up0[i] * std::cos(r) - right0[i] * std::sin(r);
    }
    float half = c.span / 2, distance = 6, near_z = 0.1f, far_z = 20;
    float sx = 0, sy = 0, tangent = 0;
    if (c.perspective) {
        // 画面に写るセンサーの高さ [mm]
        const float sensor = c.sensor_x / c.sensor_y;
        float h = c.sensor_y;
        if (c.gate_fit == "horizontal" || (c.gate_fit == "fill" && aspect > sensor) || (c.gate_fit == "overscan" && aspect < sensor)) h = c.sensor_x / aspect;
        tangent  = h / c.focal_length / 2;
        distance = c.distance;
        sx = 2 * c.shift_x * c.sensor_x / h / aspect;
        sy = 2 * c.shift_y * c.sensor_y / h;
        near_z = std::max(0.01f, distance * 0.02f);
        far_z  = distance + 20;
    }
    const Vec3 eye = {c.at[0] + back[0] * distance, c.at[1] + back[1] * distance, c.at[2] + back[2] * distance};
    const auto dot = [&](const Vec3& a) { return -(a[0] * eye[0] + a[1] * eye[1] + a[2] * eye[2]); };
    view = {right[0], up[0], back[0], 0, right[1], up[1], back[1], 0, right[2], up[2], back[2], 0, dot(right), dot(up), dot(back), 1};
    if (c.perspective) {
        const float a = 1 / (tangent * aspect), b = 1 / tangent;
        projection = {a, 0, 0, 0, 0, -b, 0, 0, sx, -sy, far_z / (near_z - far_z), -1, 0, 0, near_z * far_z / (near_z - far_z), 0};
    } else {
        projection = {1 / (half * aspect), 0, 0, 0, 0, -1 / half, 0, 0, 0, 0, 1 / (near_z - far_z), 0, 0, 0, near_z / (near_z - far_z), 1};
    }
    return true;
}

}  // namespace ergo::figure
