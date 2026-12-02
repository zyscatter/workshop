#include "../architecture.h"
#include "step9_check.h"

#include <algorithm>
#include <cmath>

namespace {
using namespace workshop;
using Point = std::array<double, 3>;

bool near(double a, double b) {
    return std::abs(a - b) < 1e-10;
}

bool samePart(const WallPart& a, const WallPart& b) {
    return a.low == b.low && a.high == b.high && a.material == b.material;
}

void testWallAndWindow() {
    WorkshopWall wall;
    const auto parts = wallParts(wall);
    const Point inward{0, 0, 1}, outward{0, 0, -1};
    step9Expect(std::all_of(parts.begin(), parts.end(), [](const WallPart& part) {
        return part.low[0] < part.high[0] && part.low[1] < part.high[1] && part.low[2] < part.high[2];
    }), "all architectural solids have nonzero width, height and depth");
    step9Expect(std::isinf(wallHitDistance(parts, {-2, 1.48, -5}, inward)) &&
                std::isinf(wallHitDistance(parts, {-2, 2.2, 1}, outward)),
                "the upstream window passes rays from belt level to eye level from both sides");

    bool allBordersBlock = true;
    for (Point probe : {Point{-3.36, 2, -5}, Point{-0.64, 2, -5},
                        Point{-2, 1.42, -5}, Point{-2, 2.80, -5}}) {
        allBordersBlock &= near(wallHitDistance(parts, probe, inward), 3.212);
    }
    step9Expect(allBordersBlock, "all four window frame bars block rays at their exterior face");
    step9Expect(near(wallHitDistance(parts, {-2, 1, -5}, inward), 3.23) &&
                near(wallHitDistance(parts, {-2, 3, -5}, inward), 3.23) &&
                near(wallHitDistance(parts, {0, 2, -5}, inward), 3.23),
                "the wall below and above the window and between the openings is solid");
    step9Expect(near(wallHitDistance(parts, {0, 2, 1}, outward), 2.53) &&
                near(wallHitDistance(parts, {0, 2, -5}, {0, 0, 2}), 1.615),
                "opposite faces are 0.24 apart and scaling a ray preserves its world parameter");
    step9Expect(near(wallHitDistance(parts, {-1, 2, -2}, {1, 0, 1}), 0.32) &&
                std::isinf(wallHitDistance(parts, {-1, 2, -2}, inward)),
                "an oblique ray enters the window and hits its inner right reveal");
    step9Expect(std::isinf(wallHitDistance(parts, {0, 2, -5}, outward)) &&
                std::isinf(wallHitDistance(parts, {0, 2, -5}, {})) &&
                near(wallHitDistance(parts, {0, 2, -1.65}, inward), 0),
                "geometry behind the ray misses, a zero direction misses, and an origin inside is blocked");

    wall.position = {3, 0.5, -7};
    const auto moved = wallParts(wall);
    bool allTranslated = true;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        for (int axis = 0; axis < 3; ++axis) {
            const double delta = wall.position[axis] - WorkshopWall{}.position[axis];
            allTranslated &= near(moved[i].low[axis] - parts[i].low[axis], delta) &&
                             near(moved[i].high[axis] - parts[i].high[axis], delta);
        }
    }
    step9Expect(allTranslated, "wall placement translates every part, including door hardware");
}

void testDoorSwing() {
    WorkshopWall wall;
    const auto closed = wallParts(wall);
    const Point hinge = doorHinge(wall), shutEdge = doorFreeEdge(wall);
    const Point forward{0, 0, 1};
    step9Expect(wall.door == DoorState::Closed &&
                near(wallHitDistance(closed, {2, 1, -5}, forward), 3.16) &&
                near(wallHitDistance(closed, {2, 2, -5}, forward), 3.146),
                "the closed leaf and its raised exterior panel block the downstream doorway");
    step9Expect(near(wallHitDistance(closed, {1.14, 1, -5}, forward), 3.23),
                "the hinge-side stop seals the installation gap behind the closed door");
    step9Expect(near(wallHitDistance(closed, {2.86, 1, -5}, forward), 3.23),
                "the latch-side stop seals the installation gap behind the closed door");
    step9Expect(near(wallHitDistance(closed, {2, 2.81, -5}, forward), 3.23),
                "the top stop conceals the workpiece through the clearance above the closed leaf");
    wall.door = DoorState::Open;
    const auto opened = wallParts(wall);
    const Point openEdge = doorFreeEdge(wall);
    const double radius = shutEdge[0] - hinge[0];
    step9Expect(hinge == doorHinge(wall) && near(radius, 1.70) &&
                near(shutEdge[2], hinge[2]) && near(openEdge[0], hinge[0]) &&
                near(openEdge[2], hinge[2] - radius) && near(openEdge[1], shutEdge[1]),
                "the hinge stays fixed and the free edge turns from +X to -Z with radius 1.70");
    step9Expect(std::isinf(wallHitDistance(opened, {2, 0.01, -5}, forward)) &&
                std::isinf(wallHitDistance(opened, {2, 2, -5}, forward)) &&
                std::isfinite(wallHitDistance(opened, {2, 2.86, -5}, forward)) &&
                std::isfinite(wallHitDistance(opened, {2.91, 2, -5}, forward)),
                "the open doorway reaches the floor and its lintel and jamb still block rays");
    // 从墙体内部向车间探测三根门挡的净尺寸，再从外侧穿过打开的门扇旁边。
    step9Expect(std::isfinite(wallHitDistance(opened, {1.159, 1, -1.65}, forward)) &&
                std::isinf(wallHitDistance(opened, {1.161, 1, -1.65}, forward)) &&
                std::isinf(wallHitDistance(opened, {2.839, 1, -1.65}, forward)) &&
                std::isfinite(wallHitDistance(opened, {2.841, 1, -1.65}, forward)) &&
                std::isinf(wallHitDistance(opened, {2, 2.789, -1.65}, forward)) &&
                std::isfinite(wallHitDistance(opened, {2, 2.791, -1.65}, forward)),
                "the stops leave an opening 1.68 wide by 2.79 high at the wall");
    step9Expect(std::isinf(wallHitDistance(opened, {1.196, 0.45, -5}, forward)) &&
                std::isinf(wallHitDistance(opened, {2.839, 2.789, -5}, forward)),
                "the open leaf and hinges leave a continuous path through the door from outside");
    step9Expect(near(wallHitDistance(opened, {0, 1, -2.60}, {1, 0, 0}), 1.115) &&
                std::isinf(wallHitDistance(closed, {0, 1, -2.60}, {1, 0, 0})),
                "the swung leaf blocks a side ray in the outside aisle that missed the closed door");
    std::size_t fixed = 0;
    for (std::size_t i = 0; i < closed.size(); ++i) {
        if (samePart(closed[i], opened[i])) ++fixed;
    }
    step9Expect(fixed == 15, "only the leaf, raised panel and handle change bounds when opening");
    step9Expect(std::all_of(opened.begin(), opened.end(), [](const WallPart& p) {
        return p.high[2] < -0.823;
    }), "the entire open assembly stays outside the belt axle ends");
    wall.door = DoorState::Closed;
    const auto closedAgain = wallParts(wall);
    step9Expect(std::equal(closed.begin(), closed.end(), closedAgain.begin(), samePart),
                "closing again restores all eighteen solids exactly");
}
} // namespace

void testStep9Geometry() {
    testWallAndWindow();
    testDoorSwing();
}
