#include "viewport_bmp.h"

#include <GL/gl.h>
#include <algorithm>
#include <cstdint>
#include <fstream>
#include <limits>
#include <new>
#include <utility>

namespace workshop {
namespace {
constexpr DWORD pixelOffset = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);

bool bitmapLayout(int width, int height, DWORD& stride, DWORD& bytes) {
    if (width <= 0 || height <= 0) return false;
    const auto row = (static_cast<std::uint64_t>(width) * 3 + 3) & ~std::uint64_t{3};
    const auto total = row * static_cast<unsigned>(height);
    if (total > std::numeric_limits<DWORD>::max() - pixelOffset) return false;
    stride = static_cast<DWORD>(row);
    bytes = static_cast<DWORD>(total);
    return true;
}

BITMAPINFO bitmapInfo(int width, int height, WORD bits) {
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = bits;
    info.bmiHeader.biCompression = BI_RGB;
    return info;
}

struct BitmapSurface {
    HDC dc = nullptr;
    HBITMAP bitmap = nullptr;
    HGDIOBJ previousObject = nullptr;
    HGLRC context = nullptr;
    HDC previousDC = wglGetCurrentDC();
    HGLRC previousContext = wglGetCurrentContext();

    bool open(int width, int height) {
        dc = CreateCompatibleDC(nullptr);
        if (!dc) return false;
        BITMAPINFO info = bitmapInfo(width, height, 32);
        void* unusedBits = nullptr;
        bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &unusedBits, nullptr, 0);
        if (!bitmap) return false;
        previousObject = SelectObject(dc, bitmap);
        if (!previousObject || previousObject == HGDI_ERROR) return false;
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

    ~BitmapSurface() {
        if (context) {
            wglMakeCurrent(previousDC, previousContext);
            wglDeleteContext(context);
        }
        if (previousObject && previousObject != HGDI_ERROR) SelectObject(dc, previousObject);
        if (bitmap) DeleteObject(bitmap);
        if (dc) DeleteDC(dc);
    }
};
bool readViewportPixels(int width, int height, GLenum buffer, ViewportImage& out,
                        std::wstring& error) {
    error.clear();
    DWORD stride, bytes;
    if (!bitmapLayout(width, height, stride, bytes)) {
        error = L"三维视口尺寸无法保存为 BMP";
        return false;
    }
    if (!wglGetCurrentContext()) {
        error = L"无法读取当前 OpenGL 视口";
        return false;
    }
    try {
        ViewportImage image{width, height, std::vector<unsigned char>(bytes)};
        GLint previousBuffer = GL_FRONT;
        glGetIntegerv(GL_READ_BUFFER, &previousBuffer);
        glPushClientAttrib(GL_CLIENT_PIXEL_STORE_BIT);
        glReadBuffer(buffer);
        glPixelStorei(GL_PACK_ALIGNMENT, 4);
        glPixelStorei(GL_PACK_ROW_LENGTH, 0);
        glPixelStorei(GL_PACK_SKIP_ROWS, 0);
        glPixelStorei(GL_PACK_SKIP_PIXELS, 0);
        glReadPixels(0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, image.bgr.data());
        glReadBuffer(previousBuffer);
        glPopClientAttrib();
        if (glGetError() != GL_NO_ERROR) {
            error = L"无法读取视口像素";
            return false;
        }
        // OpenGL 和正高度 BMP 都从底行开始，只有红、蓝通道顺序相反。
        for (int y = 0; y < height; ++y) {
            auto* p = image.bgr.data() + static_cast<std::size_t>(y) * stride;
            for (int x = 0; x < width; ++x, p += 3) std::swap(p[0], p[2]);
        }
        out = std::move(image);
    } catch (const std::bad_alloc&) {
        error = L"内存不足，无法截取当前视口";
        return false;
    }
    return true;
}
}  // namespace

bool readViewportBackBuffer(int width, int height, ViewportImage& out, std::wstring& error) {
    return readViewportPixels(width, height, GL_BACK, out, error);
}

bool captureViewportImage(int width, int height, const Simulation& simulation,
                          std::optional<PieceId> selected, const Camera& camera, const Light& light,
                          ViewportImage& out, std::wstring& error, const WorkshopWall* wall) {
    DWORD stride, bytes;
    if (!bitmapLayout(width, height, stride, bytes)) {
        error = L"三维视口尺寸无法保存为 BMP";
        return false;
    }
    BitmapSurface surface;
    if (!surface.open(width, height)) {
        error = L"无法为视口截图创建 OpenGL 绘图环境";
        return false;
    }
    drawScene(width, height, simulation, selected, camera, light, true, wall);
    return readViewportPixels(width, height, GL_FRONT, out, error);
}

bool saveViewportBmp(const std::filesystem::path& path, const ViewportImage& image,
                     std::wstring& error) {
    error.clear();
    DWORD stride, bytes;
    if (!bitmapLayout(image.width, image.height, stride, bytes) || bytes != image.bgr.size()) {
        error = L"截图像素不完整";
        return false;
    }
    auto folder = path.parent_path();
    if (folder.empty()) folder = L".";
    wchar_t temporary[MAX_PATH]{};
    if (!GetTempFileNameW(folder.c_str(), L"wsb", 0, temporary)) {
        error = L"无法在目标文件夹创建截图";
        return false;
    }
    BITMAPFILEHEADER header{};
    header.bfType = 0x4D42;
    header.bfOffBits = pixelOffset;
    header.bfSize = pixelOffset + bytes;
    BITMAPINFO info = bitmapInfo(image.width, image.height, 24);
    info.bmiHeader.biSizeImage = bytes;
    std::ofstream file(std::filesystem::path(temporary), std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(&header), sizeof(header));
    file.write(reinterpret_cast<const char*>(&info.bmiHeader), sizeof(info.bmiHeader));
    file.write(reinterpret_cast<const char*>(image.bgr.data()), bytes);
    file.close();
    if (!file) error = L"未能完整写入 BMP";
    else if (!MoveFileExW(temporary, path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        error = L"无法保存 BMP，请检查文件权限或占用状态";
    if (!error.empty()) DeleteFileW(temporary);
    return error.empty();
}

void paintViewportImage(HDC target, const ViewportImage& image) {
    if (!target || image.bgr.empty()) return;
    BITMAPINFO info = bitmapInfo(image.width, image.height, 24);
    StretchDIBits(target, 0, 0, image.width, image.height, 0, 0, image.width, image.height,
                  image.bgr.data(), &info, DIB_RGB_COLORS, SRCCOPY);
}

}  // namespace workshop
