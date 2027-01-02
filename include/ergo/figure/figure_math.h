#pragma once
/// ergo_figure — 行列と四元数の小さな道具。 行列は column-major の float[16]。

#include <array>

namespace ergo::figure {

using Mat4 = std::array<float, 16>;
using Vec3 = std::array<float, 3>;
using Quat = std::array<float, 4>;  ///< x, y, z, w

Mat4 mat4_identity();
/// a * b
Mat4 mul(const Mat4& a, const Mat4& b);
/// 逆行列。 逆が無いときは単位行列。
Mat4 inverse(const Mat4& m);
/// 移動・回転・拡大から行列を組む。
Mat4 compose(const Vec3& t, const Quat& q, const Vec3& s);
/// 点 (w = 1) を移す。
Vec3 transform_point(const Mat4& m, const Vec3& p);
/// 向き (w = 0) を移す。
Vec3 transform_dir(const Mat4& m, const Vec3& d);
Vec3 normalize(const Vec3& v);
/// 2 つの回転の間。 近い側を通る。
Quat nlerp(const Quat& a, const Quat& b, float t);
/// eye から center を見る右手系のビュー行列。
Mat4 look_at(const Vec3& eye, const Vec3& center, const Vec3& up);

}  // namespace ergo::figure
