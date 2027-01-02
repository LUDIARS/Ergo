#include "ergo/figure/figure_pose.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace ergo::figure {

void sample_pose(const Figure& figure, int clip, float seconds, FigurePose& out) {
    const std::size_t n = figure.bones.size();
    std::vector<Vec3> t(n);
    std::vector<Quat> q(n);
    for (std::size_t i = 0; i < n; ++i) {
        t[i] = figure.bones[i].translation;
        q[i] = figure.bones[i].rotation;
    }

    if (clip >= 0 && clip < static_cast<int>(figure.clips.size())) {
        const FigureClip& c = figure.clips[clip];
        float at = 0;
        if (c.frames > 1 && c.seconds > 0 && std::isfinite(seconds)) {
            const float s = c.loop ? seconds - std::floor(seconds / c.seconds) * c.seconds : std::clamp(seconds, 0.0f, c.seconds);
            at = std::clamp(s / c.seconds, 0.0f, 1.0f) * static_cast<float>(c.frames - 1);
        }
        const std::uint32_t i0 = static_cast<std::uint32_t>(at), i1 = std::min(i0 + 1, c.frames - 1);
        const float k = at - static_cast<float>(i0);
        const auto rotation = [&](std::size_t b, std::uint32_t f) {
            std::int16_t v[4];
            std::memcpy(v, figure.bin.data() + c.rotation_offset + (b * c.frames + f) * 8, 8);
            return Quat{v[0] / 32767.0f, v[1] / 32767.0f, v[2] / 32767.0f, v[3] / 32767.0f};
        };
        const auto position = [&](std::size_t b, std::uint32_t f) {
            Vec3 v;
            std::memcpy(v.data(), figure.bin.data() + c.position_offset + (b * c.frames + f) * 12, 12);
            return v;
        };
        for (std::size_t b = 0; b < c.rotation_bones.size(); ++b) q[c.rotation_bones[b]] = nlerp(rotation(b, i0), rotation(b, i1), k);
        for (std::size_t b = 0; b < c.position_bones.size(); ++b) {
            const Vec3 a = position(b, i0), d = position(b, i1);
            t[c.position_bones[b]] = {a[0] + (d[0] - a[0]) * k, a[1] + (d[1] - a[1]) * k, a[2] + (d[2] - a[2]) * k};
        }
    }

    out.bones.resize(n);
    for (std::size_t i = 0; i < n; ++i) {
        const FigureBone& b = figure.bones[i];
        out.bones[i] = mul(b.parent < 0 ? b.root : out.bones[b.parent], compose(t[i], q[i], b.scale));
    }
}

void skin_matrices(const Figure& figure, const FigureSkin& skin, const FigurePose& pose, const Mat4& placement,
                   std::vector<Mat4>& out) {
    out.resize(skin.bones.size());
    for (std::size_t i = 0; i < skin.bones.size(); ++i) {
        Mat4 inv;
        std::memcpy(inv.data(), figure.bin.data() + skin.inverse_offset + i * 64, 64);
        out[i] = mul(placement, mul(pose.bones[skin.bones[i]], inv));
    }
}

}  // namespace ergo::figure
