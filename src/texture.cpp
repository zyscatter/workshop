#include "texture.h"

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <GL/gl.h>

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>

namespace workshop {
namespace {

std::filesystem::path patternPath(const wchar_t* filename) {
    const auto relative = std::filesystem::path(L"assets") / L"textures" / filename;
    std::array<wchar_t, 32768> module{};
    const DWORD length = GetModuleFileNameW(nullptr, module.data(), static_cast<DWORD>(module.size()));
    if (length > 0 && length < module.size()) {
        const auto path = std::filesystem::path(module.data()).parent_path().parent_path() / relative;
        std::error_code error;
        if (std::filesystem::is_regular_file(path, error)) return path;
    }
    return relative;
}

PatternImage readPatternBitmap(const wchar_t* filename) {
    std::ifstream input(patternPath(filename), std::ios::binary);
    BITMAPFILEHEADER file{};
    BITMAPINFOHEADER info{};
    if (!input.read(reinterpret_cast<char*>(&file), sizeof(file)) ||
        !input.read(reinterpret_cast<char*>(&info), sizeof(info)) ||
        file.bfType != 0x4d42 || info.biSize < sizeof(info) ||
        file.bfOffBits < sizeof(file) + std::uint64_t(info.biSize) ||
        info.biWidth <= 0 || info.biHeight == 0 || info.biHeight == std::numeric_limits<LONG>::min() ||
        info.biPlanes != 1 || info.biBitCount != 24 || info.biCompression != BI_RGB) return {};

    const int height = std::abs(info.biHeight);
    const std::uint64_t rowBytes = std::uint64_t(info.biWidth) * 3;
    const std::uint64_t stride = (rowBytes + 3) & ~std::uint64_t(3);
    input.seekg(0, std::ios::end);
    const std::streamoff length = input.tellg();
    if (length < file.bfOffBits || stride * height > std::uint64_t(length - file.bfOffBits) ||
        rowBytes * height > std::vector<unsigned char>().max_size()) return {};
    input.seekg(file.bfOffBits);
    PatternImage image;
    image.width = info.biWidth;
    image.height = height;
    image.rgb.resize(static_cast<std::size_t>(rowBytes * height));
    std::vector<unsigned char> row(static_cast<std::size_t>(stride));
    for (int y = 0; y < height; ++y) {
        if (!input.read(reinterpret_cast<char*>(row.data()), static_cast<std::streamsize>(stride))) return {};
        const int bottomRow = info.biHeight > 0 ? y : height - 1 - y;
        auto* out = image.rgb.data() + static_cast<std::size_t>(rowBytes * bottomRow);
        for (std::size_t x = 0; x < rowBytes; x += 3) {
            out[x] = row[x + 2];
            out[x + 1] = row[x + 1];
            out[x + 2] = row[x];
        }
    }
    return image;
}

} // namespace

const PatternImage* patternImage(Pattern pattern) {
    if (pattern == Pattern::Stripes) {
        static const PatternImage stripes = readPatternBitmap(L"stripes.bmp");
        return stripes.rgb.empty() ? nullptr : &stripes;
    }
    if (pattern == Pattern::Checker) {
        static const PatternImage checker = readPatternBitmap(L"checker.bmp");
        return checker.rgb.empty() ? nullptr : &checker;
    }
    return nullptr;
}

bool bindPattern(Pattern pattern) {
    const PatternImage* image = patternImage(pattern);
    if (!image) {
        glDisable(GL_TEXTURE_2D);
        return false;
    }
    // OpenGL 1.1 的纹理名属于当前上下文。渲染器保留 1、2 给这两张图，
    // 重画时切换绑定即可；新建的截图上下文会单独上传，并在销毁时释放。
    const GLuint name = pattern == Pattern::Stripes ? 1 : 2;
    const bool uploaded = glIsTexture(name) == GL_TRUE;
    glBindTexture(GL_TEXTURE_2D, name);
    if (!uploaded) {
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glPushClientAttrib(GL_CLIENT_PIXEL_STORE_BIT);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
        glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, image->width, image->height, 0,
                     GL_RGB, GL_UNSIGNED_BYTE, image->rgb.data());
        glPopClientAttrib();
        GLint width = 0;
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &width);
        if (width != image->width) {
            glDeleteTextures(1, &name);
            glDisable(GL_TEXTURE_2D);
            return false;
        }
    }
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glEnable(GL_TEXTURE_2D);
    return true;
}

std::array<double, 2> textureCoordinates(const std::array<double, 3>& localVertex,
                                         const std::array<double, 3>& localFaceNormal,
                                         int repeats) {
    // 略去法线绝对分量最大的轴，斜面在剩下两轴上的投影面积最大。
    const double nx = std::abs(localFaceNormal[0]);
    const double ny = std::abs(localFaceNormal[1]);
    const double nz = std::abs(localFaceNormal[2]);
    const auto& [x, y, z] = localVertex;
    if (ny >= nx && ny >= nz) return {x * repeats, z * repeats};
    if (nx >= nz) return {z * repeats, y * repeats};
    return {x * repeats, y * repeats};
}

} // namespace workshop
