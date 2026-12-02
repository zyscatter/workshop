#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <map>
#include <mutex>
#include <utility>
#include <vector>

namespace workshop {

enum class Shape { Carton, Cylinder, Cube, Sphere, Cone, HexPrism, HexFrustum, Imported };
inline constexpr double boxHalfLength = 0.5;
inline constexpr double boxHalfWidth = 0.44;
inline constexpr double cylinderRadius = 0.40;

struct Mesh {
    std::vector<std::array<double, 3>> vertices;
    std::vector<std::array<std::size_t, 3>> triangles;
};

inline Mesh boxMesh(double halfX, double height, double halfZ) {
    // 每个顶点只存一次，每个外侧面拆成两片朝外的三角形。
    return {
        {{-halfX,0,-halfZ}, {halfX,0,-halfZ}, {halfX,0,halfZ}, {-halfX,0,halfZ},
         {-halfX,height,-halfZ}, {halfX,height,-halfZ}, {halfX,height,halfZ}, {-halfX,height,halfZ}},
        {{0,1,2}, {0,2,3}, {4,6,5}, {4,7,6},
         {0,5,1}, {0,4,5}, {3,2,6}, {3,6,7},
         {0,3,7}, {0,7,4}, {1,5,6}, {1,6,2}}
    };
}

inline constexpr double meshPi = 3.14159265358979323846;

inline std::vector<double> ringAngles(std::size_t sides) {
    std::vector<double> angles;
    angles.reserve(sides);
    for (std::size_t i = 0; i < sides; ++i) angles.push_back(2 * meshPi * i / sides);
    return angles;
}

// 截面按从底到顶的 (高度, 半径) 给出。半径为零时只建一个顶点，
// 同时适用于圆锥尖、球极点和水平端盖中心。
inline Mesh revolvedMesh(const std::vector<double>& angles, const std::vector<std::pair<double, double>>& profile) {
    Mesh mesh;
    const std::size_t sides = angles.size();
    std::size_t lower = 0;
    bool lowerIsPoint = true;
    for (const auto& [height, radius] : profile) {
        const std::size_t upper = mesh.vertices.size();
        const bool upperIsPoint = radius == 0.0;
        const std::size_t count = upperIsPoint ? 1 : sides;
        for (std::size_t i = 0; i < count; ++i) {
            const double angle = angles[i];
            mesh.vertices.push_back({radius * std::cos(angle), height, radius * std::sin(angle)});
        }
        if (upper != 0) {
            for (std::size_t i = 0; i < sides; ++i) {
                const std::size_t j = (i + 1) % sides;
                if (lowerIsPoint) {
                    mesh.triangles.push_back({lower, upper+i, upper+j});
                } else if (upperIsPoint) {
                    mesh.triangles.push_back({lower+i, upper, lower+j});
                } else {
                    mesh.triangles.push_back({lower+i, upper+i, lower+j});
                    mesh.triangles.push_back({lower+j, upper+i, upper+j});
                }
            }
        }
        lower = upper;
        lowerIsPoint = upperIsPoint;
    }
    return mesh;
}

inline Mesh sphereMesh() {
    constexpr int bands = 16;
    std::vector<std::pair<double, double>> profile{{0, 0}};
    for (int i = 1; i < bands; ++i) {
        const double latitude = meshPi * i / bands;
        profile.emplace_back(.5 * (1 - std::cos(latitude)), .5 * std::sin(latitude));
    }
    profile.emplace_back(1, 0);
    return revolvedMesh(ringAngles(32), profile);
}

inline Mesh cylinderMesh(const std::vector<double>& angles) {
    return revolvedMesh(angles, {{0,0}, {0,cylinderRadius}, {.055,cylinderRadius},
        {1.085,cylinderRadius}, {1.14,cylinderRadius}, {1.14,0}});
}

inline const Mesh& primitiveMesh(Shape shape) {
    switch (shape) {
    case Shape::Carton: {
        static const Mesh mesh = boxMesh(boxHalfLength, 1.0, boxHalfWidth);
        return mesh;
    }
    case Shape::Cube: {
        static const Mesh mesh = boxMesh(.5, 1.0, .5);
        return mesh;
    }
    case Shape::Sphere: {
        static const Mesh mesh = sphereMesh();
        return mesh;
    }
    case Shape::Cylinder: {
        static const Mesh mesh = cylinderMesh(ringAngles(96));
        return mesh;
    }
    case Shape::Cone: {
        static const Mesh mesh = revolvedMesh(ringAngles(48), {{0,0}, {0,.55}, {1.12,0}});
        return mesh;
    }
    case Shape::HexPrism: {
        static const Mesh mesh = revolvedMesh(ringAngles(6), {{0,0}, {0,.60}, {1.0,.60}, {1.0,0}});
        return mesh;
    }
    case Shape::HexFrustum: {
        static const Mesh mesh = revolvedMesh(ringAngles(6), {{0,0}, {0,.60}, {1.0,.32}, {1.0,0}});
        return mesh;
    }
    case Shape::Imported:
        break;
    }
    static const Mesh empty;
    return empty;
}

// 原圆周的 96 个方向保留。若椭圆斜放，补上此姿态下世界 X 的一对切点。
// 这样旧版解析停点也是实际网格顶点，导出后按顶点运行仍能精确复现。
inline const Mesh& cylinderMeshForPose(double lengthScale, int angleDegrees) {
    const int angle = (angleDegrees % 180 + 180) % 180;
    if ((lengthScale == 1.0 && angle % 15 == 0) || angle % 90 == 0)
        return primitiveMesh(Shape::Cylinder);
    static std::map<std::pair<double, int>, Mesh> cached;
    static std::mutex mutex;
    const auto key = std::make_pair(lengthScale, angle);
    const std::lock_guard<std::mutex> lock(mutex);
    const auto found = cached.find(key);
    if (found != cached.end()) return found->second;
    const double yaw = angle * meshPi / 180.0;
    const double tangent = std::atan2(std::sin(yaw), lengthScale * std::cos(yaw));
    auto angles = ringAngles(96);
    const double step = 2 * meshPi / angles.size();
    if (std::abs(tangent - std::round(tangent / step) * step) > 1e-12) {
        angles.push_back(tangent);
        angles.push_back(tangent + meshPi);
        std::sort(angles.begin(), angles.end());
    }
    return cached.emplace(key, cylinderMesh(angles)).first->second;
}

}  // namespace workshop
