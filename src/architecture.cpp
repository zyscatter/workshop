#include "architecture.h"

#include <algorithm>
#include <limits>

namespace workshop {
namespace {

using Point = std::array<double, 3>;
constexpr double frameWidth = 0.08;
constexpr double doorGap = 0.02;
constexpr double leafHalfThickness = 0.035;

double leafWidth(const WorkshopWall& wall) {
    return wall.doorway.width - 2.0 * (frameWidth + doorGap);
}

// Local u follows the closed leaf, and local w points into the room.
Point doorPoint(const WorkshopWall& wall, double u, double y, double w) {
    const Point hinge = doorHinge(wall);
    if (wall.door == DoorState::Open) {
        return {hinge[0] + w, hinge[1] + y, hinge[2] - u};
    }
    return {hinge[0] + u, hinge[1] + y, hinge[2] + w};
}

WallPart doorBox(const WorkshopWall& wall, double u0, double u1, double y0,
                 double y1, double w0, double w1, WallMaterial material) {
    const Point a = doorPoint(wall, u0, y0, w0);
    const Point b = doorPoint(wall, u1, y1, w1);
    return {{std::min(a[0], b[0]), a[1], std::min(a[2], b[2])},
            {std::max(a[0], b[0]), b[1], std::max(a[2], b[2])}, material};
}

} // namespace

Point doorHinge(const WorkshopWall& wall) {
    return {wall.position[0] + wall.doorway.centerX - wall.doorway.width / 2.0
                + frameWidth + doorGap,
            wall.position[1] + wall.doorway.bottom + doorGap,
            wall.position[2] - wall.thickness / 2.0 - leafHalfThickness};
}

Point doorFreeEdge(const WorkshopWall& wall) {
    return doorPoint(wall, leafWidth(wall), 0.0, 0.0);
}

WallParts wallParts(const WorkshopWall& wall) {
    const double left = -wall.length / 2.0, right = wall.length / 2.0;
    const double wl = wall.window.centerX - wall.window.width / 2.0;
    const double wr = wall.window.centerX + wall.window.width / 2.0;
    const double wb = wall.window.bottom, wt = wb + wall.window.height;
    const double dl = wall.doorway.centerX - wall.doorway.width / 2.0;
    const double dr = wall.doorway.centerX + wall.doorway.width / 2.0;
    const double db = wall.doorway.bottom, dt = db + wall.doorway.height;
    const double halfDepth = wall.thickness / 2.0;
    const double frameDepth = halfDepth + 0.018;
    const double f = frameWidth;
    // 三边门挡贴着关门时门板的背面，各压住门板边缘 0.01，挡住安装缝。
    const double stopWidth = f + doorGap + 0.01;

    auto fixedBox = [&](double x0, double x1, double y0, double y1,
                        double halfZ, WallMaterial material) -> WallPart {
        return {{wall.position[0] + x0, wall.position[1] + y0, wall.position[2] - halfZ},
                {wall.position[0] + x1, wall.position[1] + y1, wall.position[2] + halfZ},
                material};
    };

    const Point hinge = doorHinge(wall);
    auto hingePlate = [&](double height) -> WallPart {
        return {{hinge[0] - 0.045, hinge[1] + height, hinge[2] - 0.045},
                {hinge[0] + 0.045, hinge[1] + height + 0.15, hinge[2] + 0.045},
                WallMaterial::Metal};
    };
    const auto plaster = WallMaterial::Plaster, frame = WallMaterial::Frame;
    const double h = wall.doorway.height - frameWidth - 2.0 * doorGap;
    const double u = leafWidth(wall), t = leafHalfThickness;

    return {{
        fixedBox(left, wl, 0, wall.height, halfDepth, plaster),
        fixedBox(wr, dl, 0, wall.height, halfDepth, plaster),
        fixedBox(dr, right, 0, wall.height, halfDepth, plaster),
        fixedBox(wl, wr, 0, wb, halfDepth, plaster),
        fixedBox(wl, wr, wt, wall.height, halfDepth, plaster),
        fixedBox(dl, dr, dt, wall.height, halfDepth, plaster),
        fixedBox(wl, wl + f, wb, wt, frameDepth, frame),
        fixedBox(wr - f, wr, wb, wt, frameDepth, frame),
        fixedBox(wl + f, wr - f, wb, wb + f, frameDepth, frame),
        fixedBox(wl + f, wr - f, wt - f, wt, frameDepth, frame),
        fixedBox(dl, dl + stopWidth, db, dt, halfDepth, frame),
        fixedBox(dr - stopWidth, dr, db, dt, halfDepth, frame),
        fixedBox(dl + stopWidth, dr - stopWidth, dt - stopWidth, dt, halfDepth, frame),
        doorBox(wall, 0, u, 0, h, -t, t, WallMaterial::Door),
        doorBox(wall, 0.12 * u, 0.88 * u, 0.57 * h, 0.92 * h,
                -t - 0.014, -t, WallMaterial::Panel),
        doorBox(wall, 0.83 * u, 0.94 * u, 0.44 * h, 0.46 * h,
                -t - 0.075, -t, WallMaterial::Metal),
        hingePlate(0.13 * h),
        hingePlate(0.82 * h)
    }};
}

double wallHitDistance(const WallParts& parts, const Point& origin, const Point& direction) {
    const double infinity = std::numeric_limits<double>::infinity();
    if (direction == Point{}) return infinity;
    double nearest = infinity;
    for (const auto& part : parts) {
        double enter = 0.0, leave = nearest;
        for (int axis = 0; axis < 3; ++axis) {
            if (direction[axis] == 0.0) {
                if (origin[axis] < part.low[axis] || origin[axis] > part.high[axis]) {
                    leave = -1.0;
                    break;
                }
                continue;
            }
            double a = (part.low[axis] - origin[axis]) / direction[axis];
            double b = (part.high[axis] - origin[axis]) / direction[axis];
            if (a > b) std::swap(a, b);
            enter = std::max(enter, a);
            leave = std::min(leave, b);
            if (leave < enter) break;
        }
        if (enter <= leave) nearest = enter;
    }
    return nearest;
}

} // namespace workshop
