#include "../simulation.h"
#include "../scene.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>

namespace {
using workshop::Mode;
using workshop::PieceId;
using workshop::Shape;
using workshop::Simulation;

constexpr PieceId cartonId = 1, cylinderId = 2;

struct Position {
    double start, current;
};

int checks = 0;
int failures = 0;

bool near(double actual, double expected) {
    return std::abs(actual - expected) < 1e-10;
}

const char* modeName(Mode mode) {
    switch (mode) {
        case Mode::Editing: return "Editing";
        case Mode::Running: return "Running";
        case Mode::Paused: return "Paused";
    }
    return "Unknown";
}

void expectState(const Simulation& s, const std::string& label, Mode mode,
                 Position carton, Position cylinder) {
    ++checks;
    const auto* box = s.findPiece(cartonId);
    const auto* roll = s.findPiece(cylinderId);
    if (!box || !roll) {
        ++failures;
        std::cerr << "FAIL " << label << ": missing default carton #1 or cylinder #2\n";
        return;
    }
    // 箱子半长 0.5，圆柱半径 0.4；在带端 5.0 对应不同的中心坐标。
    const bool atEnd = carton.current == 4.5 || cylinder.current == 4.6;
    const double startGap = cylinder.start - carton.start;
    const double currentGap = roll->currentX - box->currentX;
    if (s.mode == mode && s.atEnd() == atEnd &&
        box->shape == Shape::Carton && roll->shape == Shape::Cylinder &&
        near(box->startX, carton.start) && near(box->currentX, carton.current) &&
        near(roll->startX, cylinder.start) && near(roll->currentX, cylinder.current) &&
        near(currentGap, startGap)) {
        return;
    }
    ++failures;
    std::cerr << std::setprecision(16) << "FAIL " << label
              << "\n  expected " << modeName(mode) << ", box(start,cur)=(" << carton.start << ", "
              << carton.current << "), cylinder=(" << cylinder.start << ", " << cylinder.current
              << "), gap=" << startGap << ", atEnd=" << atEnd
              << "\n  actual   " << modeName(s.mode) << ", box(start,cur)=(" << box->startX << ", "
              << box->currentX << "), cylinder=(" << roll->startX << ", " << roll->currentX
              << "), gap=" << currentGap << ", atEnd=" << s.atEnd() << '\n';
}

void testEditingAndSharedControls() {
    Simulation s;
    expectState(s, "defaults", Mode::Editing, {-3.5, -3.5}, {0, 0});
    s.adjustStart(cartonId, 1.5);
    expectState(s, "move carton only", Mode::Editing, {-2, -2}, {0, 0});
    s.adjustStart(cylinderId, 1.0);
    expectState(s, "switch to cylinder", Mode::Editing, {-2, -2}, {1, 1});
    s.adjustStart(cartonId, 0.5);
    s.advance(2.0);
    expectState(s, "switch back to carton; no motion in edit", Mode::Editing, {-1.5, -1.5}, {1, 1});
    s.toggleRun();
    s.advance(0.75);
    s.adjustStart(cartonId, 1.0);
    s.adjustStart(cylinderId, -1.0);
    expectState(s, "shared motion and locked starts", Mode::Running, {-1.5, -0.75}, {1, 1.75});
    s.toggleRun();
    s.advance(5.0);
    s.adjustStart(cartonId, -1.0);
    s.adjustStart(cylinderId, 1.0);
    expectState(s, "pause freezes both and locks editing", Mode::Paused, {-1.5, -0.75}, {1, 1.75});
    s.toggleRun();
    s.advance(0.25);
    expectState(s, "resume from each paused position", Mode::Running, {-1.5, -0.5}, {1, 2});
    s.reset();
    expectState(s, "R while running", Mode::Editing, {-1.5, -1.5}, {1, 1});
    s.toggleRun();
    s.advance(0.4);
    s.toggleRun();
    s.reset();
    expectState(s, "R while paused", Mode::Editing, {-1.5, -1.5}, {1, 1});
}

void testLeadingEdges() {
    Simulation s;
    s.adjustStart(cartonId, 1.5);
    s.adjustStart(cylinderId, 1.0);
    s.toggleRun();
    s.advance(1000.0);
    expectState(s, "leading cylinder stops both", Mode::Paused, {-2, 1.6}, {1, 4.6});
    s.toggleRun();
    s.advance(1.0);
    expectState(s, "space at end holds both", Mode::Paused, {-2, 1.6}, {1, 4.6});
    s.reset();
    expectState(s, "R restores each start", Mode::Editing, {-2, -2}, {1, 1});

    s.adjustStart(cartonId, 4.0);
    s.adjustStart(cylinderId, -3.0);
    s.toggleRun();
    s.advance(1000.0);
    expectState(s, "carton in front after reordering", Mode::Paused, {2, 4.5}, {-2, 0.5});

    s.reset();
    s.adjustStart(cylinderId, 4.05);
    s.toggleRun();
    s.advance(5.0);
    // 圆柱中心更靠右 0.05，但纸箱外缘更靠右 0.05。
    expectState(s, "compare outer edges, not centers", Mode::Paused, {2, 4.5}, {2.05, 4.55});

    s.reset();
    s.adjustStart(cylinderId, 0.05);
    s.toggleRun();
    s.advance(5.0);
    expectState(s, "both edges arrive together", Mode::Paused, {2, 4.5}, {2.1, 4.6});
}

void testEditingLimits() {
    Simulation s;
    s.adjustStart(cartonId, -100.0);
    s.adjustStart(cylinderId, -100.0);
    expectState(s, "shape-specific left limits", Mode::Editing, {-4.5, -4.5}, {-4.6, -4.6});
    s.adjustStart(cylinderId, 0.25);
    expectState(s, "from left cylinder limit to nearest grid mark", Mode::Editing,
                {-4.5, -4.5}, {-4.5, -4.5});
    s.adjustStart(cylinderId, 0.25);
    expectState(s, "next mark after left limit", Mode::Editing, {-4.5, -4.5}, {-4.25, -4.25});
    s.adjustStart(cylinderId, 100.0);
    expectState(s, "cylinder right limit", Mode::Editing, {-4.5, -4.5}, {4.6, 4.6});
    s.toggleRun();
    expectState(s, "start with cylinder at edge", Mode::Paused, {-4.5, -4.5}, {4.6, 4.6});
    s.reset();
    s.adjustStart(cylinderId, -0.25);
    expectState(s, "from right cylinder limit to nearest grid mark", Mode::Editing,
                {-4.5, -4.5}, {4.5, 4.5});
    s.adjustStart(cylinderId, -0.25);
    expectState(s, "next mark after right limit", Mode::Editing, {-4.5, -4.5}, {4.25, 4.25});
    s.adjustStart(cylinderId, -4.25);
    s.adjustStart(cartonId, 100.0);
    s.toggleRun();
    expectState(s, "start with carton at edge", Mode::Paused, {4.5, 4.5}, {0, 0});
}

void testElapsedTime() {
    for (int frames : {30, 60, 144}) {
        Simulation s;
        s.adjustStart(cartonId, 4.1);  // 纸箱起点 0.6，圆柱起点 3.6。
        s.adjustStart(cylinderId, 3.6);
        s.toggleRun();
        const std::string label = std::to_string(frames) + " frames: ";
        for (int i = 0; i < frames / 2; ++i) s.advance(1.0 / frames);
        expectState(s, label + "half a second", Mode::Running, {0.6, 1.1}, {3.6, 4.1});
        for (int i = frames / 2; i < frames; ++i) s.advance(1.0 / frames);
        expectState(s, label + "end on final frame", Mode::Paused, {0.6, 1.6}, {3.6, 4.6});
    }
    Simulation s;
    s.adjustStart(cylinderId, 3.6);
    s.toggleRun();
    s.advance(-1.0);
    s.advance(0);
    expectState(s, "nonpositive elapsed time", Mode::Running, {-3.5, -3.5}, {3.6, 3.6});
    s.advance(0.999999);
    expectState(s, "still moving a millionth before the end", Mode::Running,
                {-3.5, -2.500001}, {3.6, 4.599999});
    s.advance(0.000001);
    expectState(s, "final increment reaches the end", Mode::Paused, {-3.5, -2.5}, {3.6, 4.6});
}

std::string idText(std::optional<PieceId> id) {
    return id ? std::to_string(*id) : "empty";
}

void expectPick(const Simulation& s, const char* label, int width, int height,
                int x, int y, std::optional<PieceId> expected) {
    ++checks;
    const auto actual = workshop::pickWorkpiece(width, height, x, y, s);
    if (actual == expected) return;
    ++failures;
    std::cerr << "FAIL " << label << " at (" << x << ", " << y << ")"
              << "\n  expected " << idText(expected) << ", actual " << idText(actual) << '\n';
}

void testPicking() {
    Simulation s;
    s.adjustStart(cartonId, 3.5);
    s.adjustStart(cylinderId, 0.5);
    // 固定相机，箱子在 0，圆柱在 0.5。坐标为视图区左上角起算的像素。
    expectPick(s, "ground", 960, 480, 90, 400, std::nullopt);
    expectPick(s, "exposed carton", 960, 480, 458, 167, cartonId);
    expectPick(s, "exposed cylinder", 960, 480, 536, 182, cylinderId);
    expectPick(s, "overlap; carton face closer", 960, 480, 493, 187, cartonId);
    expectPick(s, "overlap; cylinder surface closer", 960, 480, 512, 160, cylinderId);
    // 顶盖投影中心约为 (516,132)，椭圆半轴约为 (32,16)。
    // (545,119) 在外接矩形内，位于椭圆上半部轮廓之外，应当点空。
    expectPick(s, "empty corner of projected cylinder cap", 960, 480, 545, 119, std::nullopt);
    expectPick(s, "same cylinder surface after aspect change", 720, 480, 402, 197, cylinderId);
    s.toggleRun();
    s.advance(2.0);
    expectPick(s, "old carton pixel after belt movement", 960, 480, 458, 167, std::nullopt);
    expectPick(s, "carton at its new projected position", 960, 480, 603, 202, cartonId);
}

void testKeyboardStartPairs() {
    // 用百分之一场景单位列刻度：两件都能到 -450..450，圆柱另有两个端点。
    std::vector<int> cylinderMarks{-460};
    for (int mark = -450; mark <= 450; mark += 25) cylinderMarks.push_back(mark);
    cylinderMarks.push_back(460);

    Simulation row;
    for (int i = 0; i < 40; ++i) {
        row.adjustStart(cartonId, -0.25);
        row.adjustStart(cylinderId, -0.25);
    }
    int pairs = 0, passed = 0;
    for (int boxMark = -450; boxMark <= 450; boxMark += 25) {
        Simulation s = row;
        for (int rollMark : cylinderMarks) {
            ++pairs;
            const int oldFailures = failures;
            // 独立几何预期：带端 500 减去两个工件最前面的外缘。
            const int room = 500 - std::max(boxMark + 50, rollMark + 40);
            const double box = boxMark / 100.0, roll = rollMark / 100.0;
            const double boxEnd = (boxMark + room) / 100.0, rollEnd = (rollMark + room) / 100.0;
            expectState(s, "grid placement", Mode::Editing, {box, box}, {roll, roll});
            s.toggleRun();
            if (room > 0) {
                const double travel = room / 100.0, first = travel / 3.0;
                constexpr double last = 0.000001;
                s.advance(first);
                expectState(s, "grid in transit", Mode::Running, {box, box + first}, {roll, roll + first});
                s.advance(travel - first - last);
                expectState(s, "grid before end", Mode::Running, {box, boxEnd - last}, {roll, rollEnd - last});
                s.advance(last);
            }
            expectState(s, "grid at end", Mode::Paused, {box, boxEnd}, {roll, rollEnd});
            s.reset();
            expectState(s, "grid R", Mode::Editing, {box, box}, {roll, roll});
            if (failures == oldFailures) ++passed;
            s.adjustStart(cylinderId, 0.25);
        }
        row.adjustStart(cartonId, 0.25);
    }
    std::cout << "Keyboard start pairs: " << passed << '/' << pairs << " passed\n";
}
}  // namespace

int main() {
    testEditingAndSharedControls();
    testLeadingEdges();
    testEditingLimits();
    testElapsedTime();
    testPicking();
    std::cout << "Step 2: " << checks - failures << '/' << checks << " checks passed\n";
    testKeyboardStartPairs();
    return failures == 0 ? 0 : 1;
}
