#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

namespace workshop {

inline constexpr double beltHalfLength = 5.0;
inline constexpr double boxHalfLength = 0.5;
inline constexpr double boxHalfWidth = 0.44;
inline constexpr double cylinderRadius = 0.40;
inline constexpr double travelLimit = beltHalfLength - boxHalfLength;
inline constexpr double beltSpeed = 1.0;  // 每秒沿 X 轴前进的场景单位数
inline constexpr double editStep = 0.25;
inline constexpr double positionTolerance = 1e-12;

enum class Mode { Editing, Running, Paused };
enum class Shape { Carton, Cylinder };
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

inline constexpr double halfLength(Shape shape) {
    return shape == Shape::Carton ? boxHalfLength : cylinderRadius;
}

struct Workpiece {
    PieceId id;
    Shape shape;
    double startX;             // 编辑时摆好的位置，运行和暂停都保留它。
    double currentX = startX;  // 绘图使用这个位置，R 将它恢复为 startX。
    double lengthScale = 1.0;  // 只改变工件本地 X 方向的长度。
    int angleDegrees = 0;      // OpenGL 绕竖直 +Y 轴的角度，范围 0..345。

    double halfExtentX() const {
        if (shape == Shape::Cylinder && lengthScale == 1.0) return cylinderRadius;
        const auto rotation = yRotation(angleDegrees);
        const double x = halfLength(shape) * lengthScale * std::abs(rotation.cosine);
        if (shape == Shape::Carton) {
            // 矩形最远的角点同时贡献 X、Z 两条半边的投影。
            return x + boxHalfWidth * std::abs(rotation.sine);
        }
        // 椭圆在世界 X 上的投影半宽，由它的两条半轴共同决定。
        return std::hypot(x, cylinderRadius * rotation.sine);
    }

    double centerLimit() const {
        return beltHalfLength - halfExtentX();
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

    std::optional<PieceId> addPiece(Shape shape) {
        if (mode != Mode::Editing || nextId == 0) return std::nullopt;
        const auto x = findFreeStart(shape);
        if (!x) return std::nullopt;
        const PieceId id = nextId;
        pieces.push_back({id, shape, *x});
        ++nextId;
        return id;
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
        const double limit = item.centerLimit();
        double next = item.startX + delta;
        // 从变形后的任一端点向内按一下，回到严格位于端点内的最近刻度。
        if (std::abs(std::abs(item.startX) - limit) <= positionTolerance &&
            delta == -std::copysign(editStep, item.startX)) {
            const double mark = (std::ceil((limit - positionTolerance) / editStep) - 1) * editStep;
            next = std::copysign(mark, item.startX);
        }
        item.startX = std::clamp(next, -limit, limit);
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
        if (std::abs(candidate.startX) > candidate.centerLimit() + positionTolerance) {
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

    std::optional<double> findFreeStart(Shape shape) const {
        // 按占用区间的左端排序。仅排序副本，保留工件本身的顺序和编号。
        std::vector<std::pair<double, double>> occupied;
        occupied.reserve(pieces.size());
        for (const auto& item : pieces) {
            const double half = item.halfExtentX();
            occupied.emplace_back(item.startX - half, item.startX + half);
        }
        std::sort(occupied.begin(), occupied.end());

        const double half = halfLength(shape);
        double left = -beltHalfLength;
        for (const auto& [begin, end] : occupied) {
            if (left + 2.0 * half <= begin + positionTolerance) break;
            left = std::max(left, end);  // 已有工件可能相互重叠。
        }
        if (left + 2.0 * half > beltHalfLength + positionTolerance) return std::nullopt;
        const double center = left + half;
        const double rightLimit = beltHalfLength - half;
        return center >= rightLimit - positionTolerance ? rightLimit : center;
    }
};

}  // namespace workshop
