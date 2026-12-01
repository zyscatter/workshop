#pragma once

#include "simulation.h"
#include <optional>

namespace workshop {

// width 和 height 均为三维视图区的客户区像素数。
void drawScene(int width, int height, const Simulation& simulation, std::optional<PieceId> selected);

// 鼠标坐标以同一视图区的左上角为原点，返回点击射线最先碰到的工件。
std::optional<PieceId> pickWorkpiece(int width, int height, int mouseX, int mouseY,
                                     const Simulation& simulation);

}  // namespace workshop
