#pragma once

#include "appearance.h"
#include "mesh.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace workshop {

inline constexpr double beltHalfLength = 5.0;
inline constexpr double travelLimit = beltHalfLength - boxHalfLength;
inline constexpr double beltSpeed = 1.0;  // 每秒沿 X 轴前进的场景单位数
inline constexpr double editStep = 0.25;
inline constexpr double positionTolerance = 1e-12;

enum class Mode { Editing, Running, Paused };
enum class TransformResult { Applied, Unchanged, OutOfBounds };
using PieceId = unsigned int;

struct YRotation {
    double cosine, sine;
};

inline YRotation yRotation(int angleDegrees) {
    const int angle = (angleDegrees % 360 + 360) % 360;
    // 将整直角单独处理，90° 时世界 X 的投影只由本地 Z 决定。
    switch (angle) {
        case 0:   return { 1.0,  0.0};
        case 90:  return { 0.0,  1.0};
        case 180: return {-1.0,  0.0};
        case 270: return { 0.0, -1.0};
    }
    constexpr double pi = 3.14159265358979323846;
    const double radians = angle * pi / 180.0;
    return {std::cos(radians), std::sin(radians)};
}

inline std::array<double, 3> transformMeshVertex(const std::array<double, 3>& vertex,
                                                  double lengthScale, YRotation rotation) {
    const double x = vertex[0] * lengthScale;
    return {x * rotation.cosine + vertex[2] * rotation.sine, vertex[1],
            -x * rotation.sine + vertex[2] * rotation.cosine};
}

struct Workpiece {
    PieceId id;
    Shape shape;
    double startX;             // 编辑时摆好的位置，运行和暂停都保留它。
    double currentX = startX;  // 绘图使用这个位置，R 将它恢复为 startX。
    double lengthScale = 1.0;  // 只改变工件本地 X 方向的长度。
    int angleDegrees = 0;      // OpenGL 绕竖直 +Y 轴的角度，范围 0..345。
    std::shared_ptr<const Mesh> importedGeometry{};
    Appearance appearance{};

    const Mesh& geometry() const {
        if (shape == Shape::Cylinder) return cylinderMeshForPose(lengthScale, angleDegrees);
        return importedGeometry ? *importedGeometry : primitiveMesh(shape);
    }

    std::array<double, 3> transformedVertex(const std::array<double, 3>& vertex) const {
        return transformMeshVertex(vertex, lengthScale, yRotation(angleDegrees));
    }

    // 相对工件原点的左右端点。导入物体的原点甚至可以在轮廓之外。
    std::pair<double, double> xOffsets() const {
        const auto rotation = yRotation(angleDegrees);
        if (shape == Shape::Cylinder) {
            // 老版圆柱一直以解析椭圆停止，保持既有停带坐标的精度。
            const double radius = lengthScale == 1.0 ? cylinderRadius :
                std::hypot(cylinderRadius * lengthScale * rotation.cosine, cylinderRadius * rotation.sine);
            return {-radius, radius};
        }
        const auto& vertices = geometry().vertices;
        if (vertices.empty()) return {0, 0};
        double left = transformMeshVertex(vertices.front(), lengthScale, rotation)[0];
        double right = left;
        for (const auto& vertex : vertices) {
            const double x = transformMeshVertex(vertex, lengthScale, rotation)[0];
            left = std::min(left, x);
            right = std::max(right, x);
        }
        return {left, right};
    }

    double halfExtentX() const {
        const auto [left, right] = xOffsets();
        return (right - left) / 2.0;
    }

    double centerLimit() const {
        return beltHalfLength - xOffsets().second;
    }

    double remainingTravel() const {
        const double remaining = centerLimit() - currentX;
        // 对称姿态的三角函数结果可能差一个浮点末位；贴端时按零路程处理。
        return std::abs(remaining) <= positionTolerance ? 0.0 : remaining;
    }
};

struct Simulation {
    Mode mode = Mode::Editing;
    std::vector<Workpiece> pieces{
        {1, Shape::Carton, -3.5},
        {2, Shape::Cylinder, 0.0},
    };

    const Workpiece* findPiece(PieceId id) const {
        const auto index = indexOf(id);
        return index == pieces.size() ? nullptr : &pieces[index];
    }

    bool setAppearance(PieceId id, const Appearance& appearance) {
        const auto index = indexOf(id);
        if (index == pieces.size()) return false;
        pieces[index].appearance = appearance;
        return true;
    }

    std::optional<PieceId> addPiece(Shape shape) {
        if (shape == Shape::Imported) return std::nullopt;
        return insertPiece({nextId, shape, 0});
    }

    std::optional<PieceId> addImported(Mesh mesh) {
        if (mode != Mode::Editing || mesh.vertices.empty() || mesh.triangles.empty()) return std::nullopt;
        Workpiece item{nextId, Shape::Imported, 0};
        item.importedGeometry = std::make_shared<const Mesh>(std::move(mesh));
        return insertPiece(std::move(item));
    }

    bool removePiece(PieceId id) {
        const auto index = indexOf(id);
        if (mode != Mode::Editing || index == pieces.size()) return false;
        pieces.erase(pieces.begin() + index);
        return true;
    }

    void adjustStart(PieceId id, double delta) {
        const auto index = indexOf(id);
        if (mode != Mode::Editing || index == pieces.size()) return;
        auto& item = pieces[index];
        const auto [left, right] = item.xOffsets();
        const double minStart = -beltHalfLength - left;
        const double maxStart = std::max(minStart, beltHalfLength - right);
        double next = item.startX + delta;
        // 端点处往里按一次，总是回到下一个四分之一刻度。
        if (std::abs(item.startX - maxStart) <= positionTolerance && delta == -editStep) {
            next = (std::ceil((maxStart - positionTolerance) / editStep) - 1) * editStep;
        } else if (std::abs(item.startX - minStart) <= positionTolerance && delta == editStep) {
            next = (std::floor((minStart + positionTolerance) / editStep) + 1) * editStep;
        }
        item.startX = std::clamp(next, minStart, maxStart);
        item.currentX = item.startX;
    }

    TransformResult transformPiece(PieceId id, int scaleSteps, int angleSteps) {
        const auto index = indexOf(id);
        if (mode != Mode::Editing || index == pieces.size()) return TransformResult::Unchanged;
        auto& item = pieces[index];
        Workpiece candidate = item;
        candidate.lengthScale = std::clamp(item.lengthScale + scaleSteps * 0.25, 0.5, 2.0);
        candidate.angleDegrees = (item.angleDegrees + (angleSteps % 24) * 15 + 360) % 360;
        if (candidate.lengthScale == item.lengthScale && candidate.angleDegrees == item.angleDegrees) {
            return TransformResult::Unchanged;
        }
        const auto [left, right] = candidate.xOffsets();
        if (candidate.startX + left < -beltHalfLength - positionTolerance ||
            candidate.startX + right > beltHalfLength + positionTolerance) {
            return TransformResult::OutOfBounds;
        }
        item = candidate;
        return TransformResult::Applied;
    }

    bool atEnd() const {
        for (const auto& item : pieces) {
            if (item.remainingTravel() <= 0.0) return true;
        }
        return false;
    }

    void toggleRun() {
        if (pieces.empty()) return;
        if (mode == Mode::Running || atEnd()) {
            mode = Mode::Paused;
        } else {
            mode = Mode::Running;
        }
    }

    void reset() {
        for (auto& item : pieces) item.currentX = item.startX;
        mode = Mode::Editing;
    }

    void advance(double elapsedSeconds) {
        if (mode != Mode::Running || pieces.empty() || elapsedSeconds <= 0.0) {
            return;
        }
        double remaining = 2.0 * beltHalfLength;
        for (const auto& item : pieces) remaining = std::min(remaining, item.remainingTravel());
        const double requested = beltSpeed * elapsedSeconds;
        // 先算整条带子的同一段位移；最后一帧以最先到端的工件为准。
        const bool stopping = requested >= remaining - positionTolerance;
        const double distance = stopping ? remaining : requested;
        for (auto& item : pieces) {
            if (stopping && item.remainingTravel() <= remaining + positionTolerance) {
                item.currentX = item.centerLimit();
            } else {
                item.currentX += distance;
            }
        }
        if (stopping) mode = Mode::Paused;
    }

private:
    PieceId nextId = 3;  // 删除和复位都不会回收编号；0 保留为编号用尽。

    std::size_t indexOf(PieceId id) const {
        for (std::size_t i = 0; i < pieces.size(); ++i) {
            if (pieces[i].id == id) return i;
        }
        return pieces.size();
    }

    std::optional<PieceId> insertPiece(Workpiece item) {
        if (mode != Mode::Editing || nextId == 0) return std::nullopt;
        const auto x = findFreeStart(item);
        if (!x) return std::nullopt;
        item.startX = item.currentX = *x;
        pieces.push_back(std::move(item));
        return nextId++;
    }

    std::optional<double> findFreeStart(const Workpiece& incoming) const {
        // 按占用区间的左端排序。仅排序副本，保留工件本身的顺序和编号。
        std::vector<std::pair<double, double>> occupied;
        occupied.reserve(pieces.size());
        for (const auto& item : pieces) {
            const auto [left, right] = item.xOffsets();
            occupied.emplace_back(item.startX + left, item.startX + right);
        }
        std::sort(occupied.begin(), occupied.end());

        const auto [minX, maxX] = incoming.xOffsets();
        const double width = maxX - minX;
        double left = -beltHalfLength;
        for (const auto& [begin, end] : occupied) {
            if (left + width <= begin + positionTolerance) break;
            left = std::max(left, end);  // 已有工件可能相互重叠。
        }
        if (left + width > beltHalfLength + positionTolerance) return std::nullopt;
        const double center = left - minX;
        const double rightLimit = beltHalfLength - maxX;
        return center >= rightLimit - positionTolerance ? rightLimit : center;
    }
};

}  // namespace workshop
