#include "render_fixture.h"
#include "step7_check.h"
#include "../viewport_bmp.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <string>
#include <vector>

namespace {
using namespace workshop;
namespace fs = std::filesystem;

std::vector<unsigned char> fileBytes(const fs::path& file) {
    std::ifstream input(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

void testBmpFile(const fs::path& path) {
    // 最底一行从红色开始，最顶一行从蓝色开始。3 个像素的行尾有 3 个填充字节。
    const ViewportImage sample{3, 2, {0,0,255, 0,255,0, 255,0,0, 0,0,0,
                                      255,0,0, 255,255,255, 0,255,255, 0,0,0}};
    std::wstring error;
    const bool saved = saveViewportBmp(path, sample, error);
    step7Expect(saved && error.empty(), "write a 3-by-2 BMP at a Unicode path");
    if (!saved) return;
    const auto before = fileBytes(path);
    step7Expect(before.size() == 78 && before[0] == 'B' && before[1] == 'M' &&
                before[2] == 78 && before[10] == 54 && before[14] == 40 &&
                before[18] == 3 && before[22] == 2 && before[28] == 24 &&
                before[34] == 24 && std::equal(sample.bgr.begin(), sample.bgr.end(), before.begin()+54),
                "BMP header and four-byte row padding match the frozen pixels");

    HBITMAP bitmap = static_cast<HBITMAP>(LoadImageW(nullptr, path.c_str(), IMAGE_BITMAP, 0, 0,
                                                     LR_LOADFROMFILE | LR_CREATEDIBSECTION));
    HDC dc = CreateCompatibleDC(nullptr);
    HGDIOBJ previous = bitmap && dc ? SelectObject(dc, bitmap) : nullptr;
    step7Expect(previous && GetPixel(dc, 0, 0) == RGB(0,0,255) &&
                GetPixel(dc, 0, 1) == RGB(255,0,0) && GetPixel(dc, 2, 0) == RGB(255,255,0),
                "Windows BMP decoder displays the expected top, bottom and right RGB colors");
    if (previous) SelectObject(dc, previous);
    if (dc) DeleteDC(dc);
    if (bitmap) DeleteObject(bitmap);

    ViewportImage incomplete = sample;
    incomplete.bgr.pop_back();
    step7Expect(!saveViewportBmp(path, incomplete, error) && !error.empty() && before == fileBytes(path),
                "an incomplete frame cannot replace an existing BMP");
    HANDLE lock = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    step7Expect(lock != INVALID_HANDLE_VALUE, "hold an existing file open without delete sharing");
    if (lock != INVALID_HANDLE_VALUE) {
        const bool failedSafely = !saveViewportBmp(path, sample, error) && !error.empty();
        CloseHandle(lock);
        step7Expect(failedSafely && before == fileBytes(path),
                    "failed final rename leaves the entire previous BMP intact");
    }
    step7Expect(!saveViewportBmp(path.parent_path()/L"missing"/L"new.bmp", sample, error) && !error.empty(),
                "a missing destination directory gives a save error");
}

void testFrozenScene(const fs::path& path) {
    constexpr int w = 515, h = 283, stride = (w*3 + 3) & ~3;
    workshop::test::BitmapContext reference;
    const bool opened = reference.open();
    step7Expect(opened, "create an independent OpenGL frame for pixel comparison");
    if (!opened) return;
    Simulation s;
    s.pieces.clear();
    const auto id = s.addPiece(Shape::HexFrustum).value();
    s.adjustStart(id, -s.findPiece(id)->startX);
    s.transformPiece(id, 2, 2);
    Appearance appearance;
    appearance.color = std::array<unsigned char,3>{195,118,65};
    appearance.finish = Finish::Glossy;
    appearance.pattern = Pattern::Stripes;
    s.setAppearance(id, appearance);
    Camera camera;
    camera.target = {0, 1.9, 0};
    camera.zoom(4);
    Light light;
    std::wstring error;
    ViewportImage edit, running, paused, right, unselected;
    step7Expect(captureViewportImage(w, h, s, id, camera, light, edit, error),
                "editing mode can capture a lit, selected, textured workpiece");
    s.toggleRun();
    s.advance(.45);
    const bool captured = captureViewportImage(w, h, s, id, camera, light, running, error);
    step7Expect(captured && s.mode == Mode::Running && s.findPiece(id)->currentX == .45,
                "capture a running frame without moving or pausing the simulation");
    if (!captured) return;
    step7Expect(wglGetCurrentContext() == reference.context && wglGetCurrentDC() == reference.dc,
                "offscreen capture restores the original drawing context");
    drawScene(w, h, s, id, camera, light);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    std::vector<unsigned char> referenceRgb(w*h*3);
    glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, referenceRgb.data());
    bool identical = running.width == w && running.height == h && running.bgr.size() == stride*h;
    for (int y = 0; identical && y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const auto i = y*stride + x*3, j = (y*w+x)*3;
            if (running.bgr[i] != referenceRgb[j+2] || running.bgr[i+1] != referenceRgb[j+1] ||
                running.bgr[i+2] != referenceRgb[j]) {
                identical = false;
                break;
            }
        }
    }
    step7Expect(identical && glGetError() == GL_NO_ERROR,
                "every saved BGR pixel equals the independent RGB OpenGL frame at odd width");
    s.advance(.5);
    s.toggleRun();
    step7Expect(captureViewportImage(w, h, s, id, camera, light, paused, error) &&
                edit.bgr != running.bgr && running.bgr != paused.bgr,
                "after movement the edit, running and paused snapshots have distinct pixels");
    s.advance(3);
    ViewportImage later;
    step7Expect(captureViewportImage(w, h, s, id, camera, light, later, error) &&
                later.bgr == paused.bgr && s.mode == Mode::Paused,
                "waiting in pause yields the exact same pixels");
    light.position[0] = 4;
    step7Expect(captureViewportImage(w, h, s, id, camera, light, right, error) && right.bgr != paused.bgr,
                "changing only the lamp changes the paused capture");
    step7Expect(captureViewportImage(w, h, s, std::nullopt, camera, light, unselected, error) &&
                unselected.bgr != right.bgr, "selection outline is included in the snapshot");
    camera.orbit(40, 10);
    step7Expect(captureViewportImage(w, h, s, std::nullopt, camera, light, later, error) &&
                later.bgr != unselected.bgr, "the capture follows the active camera");
    step7Expect(!captureViewportImage(0, h, s, id, camera, light, later, error) && !error.empty(),
                "reject a zero-width viewport");
    const auto intact = later.bgr;
    step7Expect(!captureViewportImage(std::numeric_limits<int>::max(), h, s, id, camera, light, later, error) &&
                !error.empty() && later.bgr == intact,
                "oversize BMP is rejected before allocation and preserves the last successful capture");
    const bool saved = saveViewportBmp(path, running, error);
    const auto stored = fileBytes(path);
    step7Expect(saved && stored.size() == running.bgr.size()+54 &&
                std::equal(running.bgr.begin(), running.bgr.end(), stored.begin()+54),
                "overwriting after a delay writes the original running frame");
}

void testBackBuffer() {
    constexpr int w = 83, h = 61;
    const HDC originalDC = wglGetCurrentDC();
    const HGLRC originalContext = wglGetCurrentContext();
    wglMakeCurrent(nullptr, nullptr);
    ViewportImage image;
    std::wstring error;
    step7Expect(!readViewportBackBuffer(w, h, image, error) && !error.empty(),
                "reading the window back buffer without a current context reports an error");
    HWND window = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, w, h,
                                  nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    HDC dc = window ? GetDC(window) : nullptr;
    PIXELFORMATDESCRIPTOR format{};
    format.nSize = sizeof(format);
    format.nVersion = 1;
    format.dwFlags = PFD_DRAW_TO_WINDOW | PFD_DOUBLEBUFFER | PFD_SUPPORT_OPENGL;
    format.iPixelType = PFD_TYPE_RGBA;
    format.cColorBits = 24;
    format.cDepthBits = 24;
    int index = dc ? ChoosePixelFormat(dc, &format) : 0;
    HGLRC context = index && SetPixelFormat(dc, index, &format) ? wglCreateContext(dc) : nullptr;
    const bool current = context && wglMakeCurrent(dc, context);
    step7Expect(current, "create a double-buffered Windows viewport");
    if (current) {
        glDrawBuffer(GL_BACK);
        glClearColor(1, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        glReadBuffer(GL_FRONT);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glPixelStorei(GL_PACK_ROW_LENGTH, w+8);
        glPixelStorei(GL_PACK_SKIP_PIXELS, 4);
        const bool read = readViewportBackBuffer(w, h, image, error);
        const int stride = (w*3+3)&~3;
        bool red = read && image.bgr.size() == static_cast<std::size_t>(h*stride);
        for (int y = 0; red && y < h; ++y)
            for (int x = 0; red && x < w; ++x) {
                const auto i = y*stride + 3*x;
                red = image.bgr[i] == 0 && image.bgr[i+1] == 0 && image.bgr[i+2] == 255;
            }
        step7Expect(red, "before swapping buffers the Windows viewport saves exactly its red back buffer");
        GLint buffer, alignment, rowLength, skip;
        glGetIntegerv(GL_READ_BUFFER, &buffer);
        glGetIntegerv(GL_PACK_ALIGNMENT, &alignment);
        glGetIntegerv(GL_PACK_ROW_LENGTH, &rowLength);
        glGetIntegerv(GL_PACK_SKIP_PIXELS, &skip);
        step7Expect(buffer == GL_FRONT && alignment == 1 && rowLength == w+8 && skip == 4,
                    "reading the back buffer restores the original read and pack settings");
        wglMakeCurrent(nullptr, nullptr);
    }
    if (originalContext) wglMakeCurrent(originalDC, originalContext);
    if (context) wglDeleteContext(context);
    if (dc) ReleaseDC(window, dc);
    if (window) DestroyWindow(window);
}
}

void testStep7Bmp() {
    const auto folder = fs::temp_directory_path() /
        (L"workshop-step7-bmp-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
         std::to_wstring(GetTickCount64()));
    const bool created = fs::create_directory(folder);
    step7Expect(created, "create an isolated BMP test directory");
    if (!created) return;
    const auto path = folder / L"视口-灯光.bmp";
    testBmpFile(path);
    testFrozenScene(path);
    testBackBuffer();
    fs::remove(path);
    step7Expect(fs::is_empty(folder), "successful and failed saves leave no temporary files");
    fs::remove(folder);
}
