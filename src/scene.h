#pragma once

#include "appearance.h"
#include "simulation.h"
#include <array>
#include <optional>

namespace workshop {

struct WorkshopWall;

struct Camera {
    std::array<double, 3> target{0.0, 0.95, 0.0};
    double azimuthDegrees = 26.0;
    double elevationDegrees = 30.0;
    double magnification = 1.0;

    void orbit(double dx, double dy);
    void pan(double dx, double dy, int width, int height);
    void zoom(double wheelSteps);
    void zoomAt(double wheelSteps, int x, int y, int width, int height);
    void fit(const Simulation& simulation, int width, int height, const WorkshopWall* wall = nullptr);
};

// 颜色对话框与渲染器共享每种工件的默认底色。
std::array<unsigned char,3> baseColor(const Workpiece& piece);

// width 和 height 均为三维视图区的客户区像素数。
void drawScene(int width, int height, const Simulation& simulation, std::optional<PieceId> selected,
               const Camera& camera = {}, const Light& light = {}, bool shadowsEnabled = true,
               const WorkshopWall* wall = nullptr);

// 鼠标坐标以同一视图区的左上角为原点，返回点击射线最先碰到的工件。
std::optional<PieceId> pickWorkpiece(int width, int height, int mouseX, int mouseY,
                                     const Simulation& simulation, const Camera& camera = {},
                                     const WorkshopWall* wall = nullptr);

}  // namespace workshop
