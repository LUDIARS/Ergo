#include "ergo/figure/figure_math.h"

#include <cmath>

namespace ergo::figure {

Mat4 mat4_identity() { return {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}; }

Mat4 mul(const Mat4& a, const Mat4& b) {
    Mat4 r{};
    for (int c = 0; c < 4; ++c)
        for (int i = 0; i < 4; ++i)
            r[c * 4 + i] = a[i] * b[c * 4] + a[4 + i] * b[c * 4 + 1] + a[8 + i] * b[c * 4 + 2] + a[12 + i] * b[c * 4 + 3];
    return r;
}

Mat4 inverse(const Mat4& m) {
    // 余因子。 2x2 の小行列式を使い回す。
    const float s0 = m[0] * m[5] - m[4] * m[1], s1 = m[0] * m[9] - m[8] * m[1], s2 = m[0] * m[13] - m[12] * m[1];
    const float s3 = m[4] * m[9] - m[8] * m[5], s4 = m[4] * m[13] - m[12] * m[5], s5 = m[8] * m[13] - m[12] * m[9];
    const float c5 = m[10] * m[15] - m[14] * m[11], c4 = m[6] * m[15] - m[14] * m[7], c3 = m[6] * m[11] - m[10] * m[7];
    const float c2 = m[2] * m[15] - m[14] * m[3], c1 = m[2] * m[11] - m[10] * m[3], c0 = m[2] * m[7] - m[6] * m[3];
    const float det = s0 * c5 - s1 * c4 + s2 * c3 + s3 * c2 - s4 * c1 + s5 * c0;
    if (!std::isfinite(det) || std::fabs(det) < 1e-30f) return mat4_identity();
    const float k = 1.0f / det;
    Mat4 r;
    r[0] = (m[5] * c5 - m[9] * c4 + m[13] * c3) * k;
    r[4] = (-m[4] * c5 + m[8] * c4 - m[12] * c3) * k;
    r[8] = (m[7] * s5 - m[11] * s4 + m[15] * s3) * k;
    r[12] = (-m[6] * s5 + m[10] * s4 - m[14] * s3) * k;
    r[1] = (-m[1] * c5 + m[9] * c2 - m[13] * c1) * k;
    r[5] = (m[0] * c5 - m[8] * c2 + m[12] * c1) * k;
    r[9] = (-m[3] * s5 + m[11] * s2 - m[15] * s1) * k;
    r[13] = (m[2] * s5 - m[10] * s2 + m[14] * s1) * k;
    r[2] = (m[1] * c4 - m[5] * c2 + m[13] * c0) * k;
    r[6] = (-m[0] * c4 + m[4] * c2 - m[12] * c0) * k;
    r[10] = (m[3] * s4 - m[7] * s2 + m[15] * s0) * k;
    r[14] = (-m[2] * s4 + m[6] * s2 - m[14] * s0) * k;
    r[3] = (-m[1] * c3 + m[5] * c1 - m[9] * c0) * k;
    r[7] = (m[0] * c3 - m[4] * c1 + m[8] * c0) * k;
    r[11] = (-m[3] * s3 + m[7] * s1 - m[11] * s0) * k;
    r[15] = (m[2] * s3 - m[6] * s1 + m[10] * s0) * k;
    return r;
}

Mat4 compose(const Vec3& t, const Quat& q, const Vec3& s) {
    const float x = q[0], y = q[1], z = q[2], w = q[3];
    return {(1 - 2 * (y * y + z * z)) * s[0], 2 * (x * y + z * w) * s[0], 2 * (x * z - y * w) * s[0], 0,
            2 * (x * y - z * w) * s[1], (1 - 2 * (x * x + z * z)) * s[1], 2 * (y * z + x * w) * s[1], 0,
            2 * (x * z + y * w) * s[2], 2 * (y * z - x * w) * s[2], (1 - 2 * (x * x + y * y)) * s[2], 0,
            t[0], t[1], t[2], 1};
}

Vec3 transform_point(const Mat4& m, const Vec3& p) {
    return {m[0] * p[0] + m[4] * p[1] + m[8] * p[2] + m[12], m[1] * p[0] + m[5] * p[1] + m[9] * p[2] + m[13],
            m[2] * p[0] + m[6] * p[1] + m[10] * p[2] + m[14]};
}

Vec3 transform_dir(const Mat4& m, const Vec3& d) {
    return {m[0] * d[0] + m[4] * d[1] + m[8] * d[2], m[1] * d[0] + m[5] * d[1] + m[9] * d[2],
            m[2] * d[0] + m[6] * d[1] + m[10] * d[2]};
}

Vec3 normalize(const Vec3& v) {
    const float l = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (!(l > 1e-20f)) return {0, 0, 1};
    return {v[0] / l, v[1] / l, v[2] / l};
}

Quat nlerp(const Quat& a, const Quat& b, float t) {
    const float d = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3], s = d < 0 ? -t : t;
    Quat r{a[0] * (1 - t) + b[0] * s, a[1] * (1 - t) + b[1] * s, a[2] * (1 - t) + b[2] * s, a[3] * (1 - t) + b[3] * s};
    const float l = std::sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2] + r[3] * r[3]);
    if (!(l > 1e-20f)) return {0, 0, 0, 1};
    for (float& v : r) v /= l;
    return r;
}

Mat4 look_at(const Vec3& eye, const Vec3& center, const Vec3& up) {
    const Vec3 z = normalize({eye[0] - center[0], eye[1] - center[1], eye[2] - center[2]});
    Vec3 x = {up[1] * z[2] - up[2] * z[1], up[2] * z[0] - up[0] * z[2], up[0] * z[1] - up[1] * z[0]};
    if (x[0] * x[0] + x[1] * x[1] + x[2] * x[2] < 1e-12f) x = {1, 0, 0};  // 真上・真下から見るとき
    x = normalize(x);
    const Vec3 y = {z[1] * x[2] - z[2] * x[1], z[2] * x[0] - z[0] * x[2], z[0] * x[1] - z[1] * x[0]};
    const auto dot = [&](const Vec3& a) { return -(a[0] * eye[0] + a[1] * eye[1] + a[2] * eye[2]); };
    return {x[0], y[0], z[0], 0, x[1], y[1], z[1], 0, x[2], y[2], z[2], 0, dot(x), dot(y), dot(z), 1};
}

}  // namespace ergo::figure
