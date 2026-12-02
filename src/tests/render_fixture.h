#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <GL/gl.h>

#include "../scene.h"

#include <array>
#include <cmath>

namespace workshop::test {

inline constexpr int width = 960, height = 480;

// 在内存位图上实际绘制 OpenGL 场景，覆盖相机矩阵上传和选中轮廓。
struct BitmapContext {
    HDC dc{};
    HGLRC context{};
    HBITMAP bitmap{};
    HGDIOBJ previous{};

    bool open() {
        dc = CreateCompatibleDC(nullptr);
        if (!dc) return false;
        BITMAPINFO info{};
        info.bmiHeader = {sizeof(BITMAPINFOHEADER), width, 640, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
        void* pixels = nullptr;
        bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
        if (!bitmap) return false;
        previous = SelectObject(dc, bitmap);
        PIXELFORMATDESCRIPTOR format{};
        format.nSize = sizeof(format);
        format.nVersion = 1;
        format.dwFlags = PFD_DRAW_TO_BITMAP | PFD_SUPPORT_OPENGL | PFD_SUPPORT_GDI;
        format.iPixelType = PFD_TYPE_RGBA;
        format.cColorBits = 32;
        format.cDepthBits = 24;
        const int index = ChoosePixelFormat(dc, &format);
        if (!index || !SetPixelFormat(dc, index, &format)) return false;
        context = wglCreateContext(dc);
        return context && wglMakeCurrent(dc, context);
    }

    ~BitmapContext() {
        if (context) {
            wglMakeCurrent(nullptr, nullptr);
            wglDeleteContext(context);
        }
        if (previous) SelectObject(dc, previous);
        if (bitmap) DeleteObject(bitmap);
        if (dc) DeleteDC(dc);
    }
};

struct Pixel { double x, y, depth; };

// 从 OpenGL 读回实际使用的矩阵，独立正向投影世界坐标，再交给程序反向拾取。
struct Frame {
    int w, h;
    std::array<double, 16> model{}, projection{};

    Frame(const Simulation& s, const Camera& c, int w = width, int h = height,
          std::optional<PieceId> selected = std::nullopt, const WorkshopWall* wall = nullptr) : w(w), h(h) {
        workshop::drawScene(w, h, s, selected, c, {}, true, wall);
        glGetDoublev(GL_MODELVIEW_MATRIX, model.data());
        glGetDoublev(GL_PROJECTION_MATRIX, projection.data());
    }

    Pixel project(double x, double y, double z) const {
        const double horizontal = model[0]*x + model[4]*y + model[8]*z + model[12];
        const double vertical = model[1]*x + model[5]*y + model[9]*z + model[13];
        const double depth = model[2]*x + model[6]*y + model[10]*z + model[14];
        return {(1 + projection[0]*horizontal + projection[12]) * w / 2,
                (1 - projection[5]*vertical - projection[13]) * h / 2,
                projection[10]*depth + projection[14]};
    }
};

inline std::optional<PieceId> pick(const Frame& frame, const Pixel& pixel, const Simulation& s,
                            const Camera& c) {
    return workshop::pickWorkpiece(frame.w, frame.h, int(std::floor(pixel.x)),
                                  int(std::floor(pixel.y)), s, c);
}

}  // namespace workshop::test
