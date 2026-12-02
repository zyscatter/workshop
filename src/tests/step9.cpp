#include "step9_check.h"
#include "render_fixture.h"
#include "../architecture.h"
#include "../viewport_bmp.h"

#include <algorithm>
#include <exception>
#include <fstream>
#include <iostream>
#include <iterator>

namespace {
using namespace workshop;
int checks = 0, failures = 0;

void testPausedDoorSnapshots() {
    Simulation s;
    s.removePiece(1);
    s.removePiece(2);
    const PieceId id = s.addPiece(Shape::HexFrustum).value();
    s.adjustStart(id, -3.75 - s.findPiece(id)->startX);
    s.toggleRun();
    s.advance(5.75);
    s.toggleRun();

    WorkshopWall wall;
    Camera camera;
    camera.target = {2, 1.9, 0};
    camera.magnification = 2.4; // 让门框的安装缝也覆盖多个像素。
    camera.azimuthDegrees = 180;
    camera.elevationDegrees = 10;
    constexpr int width = 800, height = 400;
    test::BitmapContext reference;
    const bool ready = reference.open();
    step9Expect(ready, "create an independent OpenGL context for the paused door probe");
    if (!ready) return;
    test::Frame frame(s, camera, width, height, std::nullopt, &wall);
    const auto point = frame.project(2.0, 2.05, 0);
    const int x = static_cast<int>(std::floor(point.x)), y = static_cast<int>(std::floor(point.y));
    const auto pick = [&] { return pickWorkpiece(width, height, x, y, s, camera, &wall); };
    std::wstring error;
    const auto capture = [&](const Simulation& state, ViewportImage& image) {
        return captureViewportImage(width, height, state, std::nullopt, camera, {}, image, error, &wall);
    };
    Simulation empty;
    empty.removePiece(1);
    empty.removePiece(2);
    ViewportImage closed, closedEmpty, open, openEmpty;
    step9Expect(!pick(), "the closed door clears the pick at the paused frustum pixel");
    const bool gotClosed = capture(s, closed) && capture(empty, closedEmpty);
    wall.door = DoorState::Open;
    const bool gotOpen = capture(s, open) && capture(empty, openEmpty);
    step9Expect(pick() == id, "the identical pixel selects the original ID through the open doorway");
    s.advance(3);
    step9Expect(s.mode == Mode::Paused && s.findPiece(id)->currentX == 2.0,
                "opening the door and waiting three seconds leaves the transport paused at X=2");
    step9Expect(gotClosed && gotOpen, "both paused door states and their empty controls can be captured");
    if (!gotClosed || !gotOpen) return;
    step9Expect(closed.bgr == closedEmpty.bgr,
                "the closed-door view equals the empty view even along the top and side seams");
    const size_t offset = (height - 1 - y) * ((width * 3 + 3) & ~3) + 3 * x;
    const auto color = [offset](const ViewportImage& image) {
        return std::array<unsigned char, 3>{image.bgr.at(offset), image.bgr.at(offset+1), image.bgr.at(offset+2)};
    };
    step9Expect(color(closed) == color(closedEmpty), "the closed door conceals the frustum in the saved view");
    step9Expect(color(open) != color(openEmpty) && color(open) != color(closed),
                "the visible color through the doorway comes from the frustum");

    s.toggleRun();
    s.advance(.5);
    step9Expect(s.mode == Mode::Running && s.findPiece(id)->currentX == 2.5,
                "resume advances exactly half a unit from the paused position");
    s.reset();
    step9Expect(s.mode == Mode::Editing && s.findPiece(id)->currentX == -3.75 &&
                wall.door == DoorState::Open, "R restores the chosen start and preserves the open door");

    wchar_t temporary[MAX_PATH]{};
    const auto folder = std::filesystem::temp_directory_path();
    const bool gotFile = GetTempFileNameW(folder.c_str(), L"ws9", 0, temporary) != 0;
    step9Expect(gotFile, "allocate a unique file for the frozen closed-door picture");
    if (!gotFile) return;
    const bool saved = saveViewportBmp(temporary, closed, error);
    std::vector<unsigned char> bytes;
    {
        std::ifstream input(std::filesystem::path(temporary), std::ios::binary);
        bytes.assign(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
    }
    DeleteFileW(temporary);
    constexpr size_t header = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
    step9Expect(saved && bytes.size() == header + closed.bgr.size() &&
                std::equal(closed.bgr.begin(), closed.bgr.end(), bytes.begin() + header),
                "saving after reopening and resetting still writes the original closed-door pixels");
}

void runGroup(const char* name, void (*test)()) {
    const int before = checks, failedBefore = failures;
    test();
    std::cout << name << ": " << checks - before - (failures - failedBefore)
              << '/' << checks - before << '\n';
}
} // namespace

void step9Expect(bool passed, const char* description) {
    ++checks;
    if (!passed) { ++failures; std::cerr << "FAIL " << description << '\n'; }
}

int main() {
    try {
        runGroup("Wall openings and hinge", testStep9Geometry);
        runGroup("Wall rendering and picking", testStep9Scene);
        runGroup("Paused door snapshots and transport", testPausedDoorSnapshots);
    } catch (const std::exception& error) {
        std::cerr << "Step 9: " << error.what() << '\n';
        return 1;
    }
    std::cout << "Step 9: " << checks - failures << '/' << checks << " checks passed\n";
    return failures ? 1 : 0;
}
