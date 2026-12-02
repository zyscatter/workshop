#pragma once

#include "simulation.h"

namespace workshop {

inline constexpr double beltSurfaceY = 1.48;
inline constexpr double beltSurfaceHalfX = beltHalfLength - .18; // 平直带面到滚筒中心为止
inline constexpr double beltSurfaceHalfZ = .72;

using ShadowPoint = std::array<double, 2>; // 世界坐标 (X, Z)
using ShadowPolygon = std::vector<ShadowPoint>;

// 每个多边形来自一个网格三角面。绘制时取所有多边形覆盖区域的并集。
std::vector<ShadowPolygon> beltShadowPolygons(const Simulation& simulation, const Light& light);

} // namespace workshop
