#pragma once

#include <array>

namespace workshop {

enum class DoorState { Closed = 0, Open = 90 };
enum class WallMaterial { Plaster, Frame, Door, Panel, Metal };

// All parts use world coordinates. With the two supported door angles every
// rectangular solid, including the moving leaf, remains axis-aligned.
struct WallPart {
    std::array<double, 3> low, high;
    WallMaterial material;
};

struct WallOpening {
    double centerX, bottom, width, height;
};

struct WorkshopWall {
    std::array<double, 3> position{0.0, 0.0, -1.65}; // bottom center
    double length = 10.0, height = 3.55, thickness = 0.24;
    WallOpening window{-2.0, 1.38, 2.80, 1.46};
    WallOpening doorway{2.0, 0.0, 1.90, 2.90}; // opens down to the floor
    DoorState door = DoorState::Closed;
};

using WallParts = std::array<WallPart, 18>;

std::array<double, 3> doorHinge(const WorkshopWall& wall);
std::array<double, 3> doorFreeEdge(const WorkshopWall& wall);
WallParts wallParts(const WorkshopWall& wall);

// Returns the first t >= 0 along origin + t * direction, or +infinity.
double wallHitDistance(const WallParts& parts, const std::array<double, 3>& origin,
                       const std::array<double, 3>& direction);

} // namespace workshop
