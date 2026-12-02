#include "step8_check.h"
#include "render_fixture.h"
#include "../viewport_bmp.h"
#include "../shadow.h"

#include <exception>
#include <iostream>

namespace {
using namespace workshop;
int checks = 0, failures = 0;

void testShadowSnapshots() {
    // 模拟一次完整的演示，从编辑起点到暂停双灯截图，最后按 R 回到同一帧。
    Simulation s;
    s.removePiece(2);
    const PieceId id = s.addPiece(Shape::HexFrustum).value();
    s.adjustStart(id, -1.0 - s.findPiece(id)->startX);
    s.transformPiece(id, 2, 2);
    Camera camera;
    camera.target = {0, beltSurfaceY, 0};
    camera.azimuthDegrees = 0;
    camera.elevationDegrees = 75;
    camera.magnification = 2.5;
    constexpr int w = 640, h = 320;
    Light left, right;
    right.position[0] = 4;
    std::wstring error;
    auto capture = [&](const Simulation& scene, const Light& light, ViewportImage& image) {
        return captureViewportImage(w, h, scene, id, camera, light, image, error);
    };
    ViewportImage start, pausedLeft, pausedRight;
    const bool capturedStart = capture(s, left, start);
    s.toggleRun();
    s.advance(1.0);
    s.toggleRun();
    const bool capturedLeft = capture(s, left, pausedLeft);
    const bool capturedRight = capture(s, right, pausedRight);
    step8Expect(capturedStart && capturedLeft && capturedRight && s.mode == Mode::Paused &&
                std::abs(s.findPiece(id)->currentX) < positionTolerance,
                "both snapshot commands preserve the same paused frustum position");
    if (!capturedStart || !capturedLeft || !capturedRight) return;
    Simulation withoutFrustum = s;
    withoutFrustum.reset();
    withoutFrustum.removePiece(id);
    ViewportImage bareLeft, bareRight;
    const bool capturedBare = capture(withoutFrustum, left, bareLeft) &&
                              capture(withoutFrustum, right, bareRight);
    test::BitmapContext reference;
    const bool ready = capturedBare && reference.open();
    step8Expect(ready, "capture bare belt reference frames under each lamp");
    if (!ready) return;
    test::Frame frame(s, camera, w, h);
    // 用带面世界点找像素，不把带面自身随灯位的亮度变化误认为阴影。
    auto redAt = [&](const ViewportImage& image, double x) -> int {
        const auto pixel = frame.project(x, beltSurfaceY, -.45);
        const int row = h - 1 - static_cast<int>(std::floor(pixel.y));
        const int column = static_cast<int>(std::floor(pixel.x));
        return image.bgr.at(row * ((w * 3 + 3) & ~3) + column * 3 + 2);
    };
    const int leftLampEast = redAt(bareLeft, .90) - redAt(pausedLeft, .90);
    const int leftLampWest = redAt(bareLeft, -.90) - redAt(pausedLeft, -.90);
    const int rightLampEast = redAt(bareRight, .90) - redAt(pausedRight, .90);
    const int rightLampWest = redAt(bareRight, -.90) - redAt(pausedRight, -.90);
    step8Expect(leftLampEast > 5 && leftLampWest == 0, "captured left lamp shadow darkens only the east probe");
    step8Expect(rightLampWest > 5 && rightLampEast == 0, "captured right lamp shadow darkens only the west probe");
    std::cout << "BMP red-channel decrease at west/east probes: left lamp "
              << leftLampWest << '/' << leftLampEast << ", right lamp "
              << rightLampWest << '/' << rightLampEast << '\n';

    // 使用正式写盘入口，并交给 Windows 位图解码器重新读取两个探针。
    wchar_t folder[MAX_PATH]{}, name[MAX_PATH]{};
    const DWORD length = GetTempPathW(MAX_PATH, folder);
    const bool temporary = length && length < MAX_PATH && GetTempFileNameW(folder, L"ws8", 0, name);
    bool decoded = false;
    if (temporary && saveViewportBmp(name, pausedLeft, error)) {
        HBITMAP bitmap = static_cast<HBITMAP>(LoadImageW(nullptr, name, IMAGE_BITMAP, 0, 0,
                                              LR_LOADFROMFILE | LR_CREATEDIBSECTION));
        HDC dc = bitmap ? CreateCompatibleDC(nullptr) : nullptr;
        HGDIOBJ previous = dc ? SelectObject(dc, bitmap) : nullptr;
        if (previous && previous != HGDI_ERROR) {
            decoded = true;
            for (double x : {-.90, .90}) {
                const auto pixel = frame.project(x, beltSurfaceY, -.45);
                const COLORREF color = GetPixel(dc, int(pixel.x), int(pixel.y));
                decoded = decoded && color != CLR_INVALID && GetRValue(color) == redAt(pausedLeft, x);
            }
            SelectObject(dc, previous);
        }
        if (dc) DeleteDC(dc);
        if (bitmap) DeleteObject(bitmap);
    }
    if (temporary) DeleteFileW(name);
    step8Expect(decoded, "saved BMP decodes to the captured illuminated and shadowed belt samples");
    s.toggleRun();
    s.advance(10);
    const double expected = beltHalfLength - .6 * 1.5 * std::cos(std::acos(-1.)/6);
    step8Expect(s.atEnd() && std::abs(s.findPiece(id)->currentX - expected) < positionTolerance,
                "frustum still stops at 4.22 while the projected shadow clips at the flat belt end");
    s.reset();
    ViewportImage reset;
    step8Expect(capture(s, left, reset) && reset.bgr == start.bgr &&
                std::abs(s.findPiece(id)->currentX + 1) < positionTolerance,
                "reset restores the original position and every pixel of the starting shadow");
}

void runGroup(const char* name, void (*test)()) {
    const int before = checks, failedBefore = failures;
    test();
    std::cout << name << ": " << checks - before - (failures - failedBefore)
              << '/' << checks - before << '\n';
}
} // namespace

void step8Expect(bool passed, const char* description) {
    ++checks;
    if (!passed) { ++failures; std::cerr << "FAIL " << description << '\n'; }
}

int main() {
    try {
        runGroup("Shadow projection and clipping", testStep8Geometry);
        runGroup("Shadow rendering and picking", testStep8Scene);
        runGroup("Shadow BMP and transport", testShadowSnapshots);
    } catch (const std::exception& error) {
        std::cerr << "Step 8: " << error.what() << '\n';
        return 1;
    }
    std::cout << "Step 8: " << checks - failures << '/' << checks << " checks passed\n";
    return failures ? 1 : 0;
}
