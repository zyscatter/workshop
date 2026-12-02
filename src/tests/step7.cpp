#include "step7_check.h"
#include "obj.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cmath>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>

namespace {
using namespace workshop;
int checks = 0, failures = 0;

void testAppearanceAndMotion() {
    Simulation simulation;
    const auto id = simulation.addPiece(Shape::HexFrustum);
    if (!id) { step7Expect(false, "add frustum to the default workshop"); return; }
    const auto* f = simulation.findPiece(*id);
    step7Expect(!f->appearance.color && f->appearance.finish == Finish::Matte &&
                f->appearance.pattern == Pattern::None && f->appearance.repeats == 2,
                "new workpieces start in their original matte material");
    simulation.adjustStart(*id, 2.0 - f->startX);
    simulation.transformPiece(*id, 2, 2);
    Appearance a;
    a.color = std::array<unsigned char, 3>{50, 120, 180};
    a.finish = Finish::Glossy;
    a.pattern = Pattern::Stripes;
    a.repeats = 3;
    step7Expect(simulation.setAppearance(*id, a) && !simulation.setAppearance(999, a),
                "appearance changes only an existing ID");
    step7Expect(!simulation.findPiece(2)->appearance.color && simulation.findPiece(2)->appearance.pattern == Pattern::None,
                "the neighboring cylinder keeps its own appearance");
    simulation.toggleRun();
    simulation.advance(.45);
    simulation.toggleRun();
    a.pattern = Pattern::Checker;
    simulation.setAppearance(*id, a);
    simulation.advance(4);
    step7Expect(simulation.mode == Mode::Paused && std::abs(f->currentX - 2.45) < 1e-10,
                "changing a paused workpiece leaves its position and mode intact");
    simulation.toggleRun();
    simulation.advance(10);
    const double stop = 5 - .6 * 1.5 * std::cos(30 * std::acos(-1.) / 180);
    step7Expect(simulation.atEnd() && std::abs(f->currentX - stop) < 1e-10 &&
                std::abs(simulation.findPiece(2)->currentX - (stop - 2)) < 1e-10,
                "decorated frustum and passenger stop at displayed 4.22 and 2.22");
    simulation.reset();
    step7Expect(f->currentX == f->startX && std::abs(f->startX - 2) < positionTolerance &&
                f->angleDegrees == 30 && f->lengthScale == 1.5 &&
                f->appearance.color == a.color && f->appearance.finish == a.finish &&
                f->appearance.pattern == a.pattern && f->appearance.repeats == 3,
                "reset restores the origin and retains pose, color, gloss, pattern and density");
    simulation.toggleRun();
    simulation.advance(10);
    step7Expect(std::abs(f->currentX - stop) < 1e-10, "second run reaches the same end after reset");
}

void testGeometryOnlyObj() {
    wchar_t folder[MAX_PATH]{}, name[MAX_PATH]{};
    const auto length = GetTempPathW(MAX_PATH, folder);
    if (!length || length >= MAX_PATH || !GetTempFileNameW(folder, L"ws7", 0, name)) {
        step7Expect(false, "temporary file for OBJ comparison"); return;
    }
    const std::filesystem::path path(name);
    Workpiece piece{1, Shape::HexFrustum, 2};
    piece.lengthScale = 1.5;
    piece.angleDegrees = 30;
    auto exportText = [&]() {
        std::wstring error;
        if (!saveObj(path, piece, error)) return std::string{};
        std::ifstream input(path, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(input), {});
    };
    const auto plain = exportText();
    piece.appearance = {std::array<unsigned char, 3>{64, 100, 180}, Finish::Glossy, Pattern::Checker, 5};
    const auto decorated = exportText();
    step7Expect(!plain.empty() && plain == decorated, "changing the material leaves every exported OBJ byte intact");
    Mesh mesh;
    std::wstring error;
    Simulation scene;
    const auto id = loadObj(path, mesh, error) ? scene.addImported(std::move(mesh)) : std::nullopt;
    const auto* item = id ? scene.findPiece(*id) : nullptr;
    step7Expect(item && !item->appearance.color && item->appearance.finish == Finish::Matte &&
                item->appearance.pattern == Pattern::None, "imported OBJ starts with default appearance");
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
}

void runGroup(const char* name, void (*run)()) {
    const int before = checks, failedBefore = failures;
    run();
    std::cout << name << ": " << checks - before - (failures - failedBefore) << '/' << checks - before << '\n';
}
} // namespace

void step7Expect(bool condition, const char* description) {
    ++checks;
    if (!condition) { ++failures; std::cerr << "FAIL " << description << '\n'; }
}

int main() {
    try {
        runGroup("Textures", testStep7Texture);
        runGroup("Appearance and motion", testAppearanceAndMotion);
        runGroup("Geometry-only OBJ", testGeometryOnlyObj);
        runGroup("World lighting and materials", testStep7Scene);
        runGroup("Viewport BMP", testStep7Bmp);
    } catch (const std::exception& e) {
        std::cerr << "Step 7: " << e.what() << '\n';
        return 1;
    }
    std::cout << "Step 7: " << checks - failures << '/' << checks << " checks passed\n";
    return failures ? 1 : 0;
}
