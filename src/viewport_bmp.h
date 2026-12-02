#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <filesystem>
#include <string>
#include <vector>

#include "scene.h"

namespace workshop {

struct ViewportImage {
    int width = 0, height = 0;
    // 24 位 BGR，最底一行在前，每行尾部补齐到四字节。
    std::vector<unsigned char> bgr;
};

bool readViewportBackBuffer(int width, int height, ViewportImage& out, std::wstring& error);
bool captureViewportImage(int width, int height, const Simulation& simulation,
                          std::optional<PieceId> selected, const Camera& camera, const Light& light,
                          ViewportImage& out, std::wstring& error, const WorkshopWall* wall = nullptr);
bool saveViewportBmp(const std::filesystem::path& path, const ViewportImage& image,
                     std::wstring& error);
void paintViewportImage(HDC target, const ViewportImage& image);

}  // namespace workshop
