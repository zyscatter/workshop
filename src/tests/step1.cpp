#include "../simulation.h"

#include <cmath>
#include <iomanip>
#include <iostream>
#include <string>

using workshop::Mode;
using workshop::PieceId;
using workshop::Simulation;

namespace {

constexpr PieceId cartonId = 1, cylinderId = 2;

int failures = 0;
int checks = 0;

Simulation cartonBaseline() {
    Simulation s;
    // 将第二步的圆柱放到最左侧，保留第一步由纸箱先碰到带端的条件。
    s.adjustStart(cylinderId, -100.0);
    return s;
}

const char* modeName(Mode mode) {
    switch (mode) {
        case Mode::Editing: return "Editing";
        case Mode::Running: return "Running";
        case Mode::Paused:  return "Paused";
    }
    return "Unknown";
}

void expectState(const std::string& label, const Simulation& s,
                 Mode mode, double start, double current) {
    ++checks;
    const auto* carton = s.findPiece(cartonId);
    if (!carton) {
        ++failures;
        std::cerr << "FAIL " << label << ": missing carton #1\n";
        return;
    }
    // 带端必须精确贴边，其余位置允许逐帧相加产生微小舍入误差。
    const bool atEnd = current == -4.5 || current == 4.5;
    const bool positionMatches = atEnd ? carton->currentX == current
                                       : std::abs(carton->currentX - current) < 1e-10;
    if (s.mode == mode && std::abs(carton->startX - start) < 1e-10 && positionMatches) {
        return;
    }
    ++failures;
    std::cerr << std::setprecision(17) << "FAIL " << label
              << "\n  expected " << modeName(mode) << ", start=" << start << ", current=" << current
              << "\n  actual   " << modeName(s.mode) << ", start=" << carton->startX
              << ", current=" << carton->currentX << '\n';
}

void testTwoStarts() {
    Simulation s = cartonBaseline();
    expectState("initial", s, Mode::Editing, -3.5, -3.5);
    double previousStart = -3.5;
    for (double start : {0.0, 3.5}) {
        const std::string label = "start " + std::to_string(start) + ": ";
        s.adjustStart(cartonId, start - previousStart);
        previousStart = start;
        s.advance(3.0);
        expectState(label + "position while editing", s, Mode::Editing, start, start);
        s.toggleRun();
        s.advance(0.25);
        s.adjustStart(cartonId, -1.0);
        expectState(label + "ignore edits while running", s, Mode::Running, start, start + 0.25);
        s.toggleRun();
        s.advance(5.0);
        s.adjustStart(cartonId, 1.0);
        expectState(label + "hold position for 5s", s, Mode::Paused, start, start + 0.25);
        s.toggleRun();
        s.advance(0.5);
        expectState(label + "resume", s, Mode::Running, start, start + 0.75);
        s.reset();
        expectState(label + "R while running", s, Mode::Editing, start, start);
    }
}

void testBeltEnds() {
    Simulation s = cartonBaseline();
    s.adjustStart(cartonId, -100.0);
    expectState("left edit limit", s, Mode::Editing, -4.5, -4.5);
    s.toggleRun();
    s.advance(60.0);
    expectState("overshoot right end", s, Mode::Paused, -4.5, 4.5);
    s.toggleRun();
    s.advance(1.0);
    expectState("space at right end", s, Mode::Paused, -4.5, 4.5);
    s.reset();
    expectState("R while paused", s, Mode::Editing, -4.5, -4.5);
    s.adjustStart(cartonId, 100.0);
    expectState("right edit limit", s, Mode::Editing, 4.5, 4.5);
    s.toggleRun();
    expectState("start at right end", s, Mode::Paused, 4.5, 4.5);
}

void testElapsedTime() {
    for (int frames : {30, 60, 144}) {
        const std::string label = std::to_string(frames) + " frames: ";
        Simulation s = cartonBaseline();
        s.toggleRun();
        for (int i = 0; i < frames; ++i) s.advance(1.0 / frames);
        expectState(label + "one second", s, Mode::Running, -3.5, -2.5);
        s.reset();
        s.adjustStart(cartonId, 7.0);
        s.toggleRun();
        for (int i = 0; i < frames; ++i) s.advance(1.0 / frames);
        expectState(label + "reach end in one second", s, Mode::Paused, 3.5, 4.5);
    }

    Simulation s = cartonBaseline();
    s.toggleRun();
    for (double dt : {0.01, 0.49, 0.13, 0.37}) s.advance(dt);
    expectState("uneven frames totalling one second", s, Mode::Running, -3.5, -2.5);
    s.advance(0.0);
    expectState("zero elapsed time", s, Mode::Running, -3.5, -2.5);
    s.advance(-0.75);
    expectState("negative elapsed time", s, Mode::Running, -3.5, -2.5);

    s.reset();
    s.adjustStart(cartonId, 7.0);
    s.toggleRun();
    s.advance(0.999999);
    expectState("still moving just before the end", s, Mode::Running, 3.5, 4.499999);
    s.advance(0.000001);
    expectState("stop on the final increment", s, Mode::Paused, 3.5, 4.5);
}

}  // namespace

int main() {
    testTwoStarts();
    testBeltEnds();
    testElapsedTime();
    std::cout << checks - failures << '/' << checks << " checks passed\n";
    return failures == 0 ? 0 : 1;
}
