#pragma once

#include "simulation.h"

#include <filesystem>
#include <string>

namespace workshop {

// 读取成功后替换 out，保留模型的水平局部原点，并将已引用顶点的最低点落在 y=0。
bool loadObj(const std::filesystem::path& path, Mesh& out, std::wstring& error);

// 烘焙工件自身的伸缩与旋转，文件中只有局部顶点和三角面。
bool saveObj(const std::filesystem::path& path, const Workpiece& piece, std::wstring& error);

}  // namespace workshop
