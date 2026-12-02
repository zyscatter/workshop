#include "render_fixture.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <string>

namespace {
using workshop::Camera;
using workshop::Mode;
using workshop::PieceId;
using workshop::Simulation;

using workshop::test::width;
using workshop::test::height;
using workshop::test::BitmapContext;
using workshop::test::Frame;
using workshop::test::Pixel;
using workshop::test::pick;
int checks = 0, failures = 0;

void expect(bool condition, const std::string& label) {
    ++checks;
    if (!condition) {
        ++failures;
        std::cerr << "FAIL " << label << '\n';
    }
}

bool nearlyEqual(double a, double b) {
    return std::abs(a - b) < 1e-5;
}

int redAt(const Frame& frame, double x, double y, double z) {
    const Pixel p = frame.project(x, y, z);
    std::array<unsigned char, 4> rgba{};
    glReadPixels(int(p.x), frame.h - 1 - int(p.y), 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
    return rgba[0];
}

void testMouseOperations() {
    Simulation s;
    s.adjustStart(1, 5.5);
    s.transformPiece(1, 4, 0);
    Camera c;
    Frame initial(s, c);
    expect(workshop::pickWorkpiece(width, height, 559, 158, s, c) == 1,
           "default camera keeps the step-4 click");
    Pixel start = initial.project(2, 2.1, 0.44);
    expect(pick(initial, start, s, c) == 1, "front face selects carton");
    const int mouseX = int(start.x), mouseY = int(start.y);
    c.zoomAt(3, mouseX, mouseY, width, height);
    Frame enlarged(s, c);
    Pixel anchor = enlarged.project(2, 2.1, 0.44);
    expect(std::hypot(anchor.x - start.x, anchor.y - start.y) < 1.1,
           "wheel keeps the face beneath the cursor");
    expect(enlarged.projection[0] > initial.projection[0] * 1.5 &&
           pick(enlarged, start, s, c) == 1, "front face grows and remains selectable");
    // 长箱的首条黑线及旁边的浅色纸面。对照真实像素，随后从背面采样同两处。
    expect(redAt(enlarged, 1.244, 1.83, .446) < 100 && redAt(enlarged, 1.77, 1.83, .444) > 195,
           "front side shows a dark barcode on light paper");
    c.pan(-210, 100, width, height);
    Frame panned(s, c);
    Pixel moved = panned.project(2, 2.1, 0.44);
    expect(nearlyEqual(moved.x - anchor.x, -210) && nearlyEqual(moved.y - anchor.y, 100),
           "middle drag moves the image by the pointer delta");
    expect(!pick(panned, start, s, c), "ground at the old carton pixel clears selection");
    expect(pick(panned, moved, s, c) == 1, "panned front face selects same id");
    c.orbit(360, 0);
    c.fit(s, width, height);
    Frame back(s, c);
    expect(nearlyEqual(initial.model[10], -back.model[10]) && nearlyEqual(initial.model[6], back.model[6]),
           "horizontal half orbit reaches the back with the same elevation");
    expect(pick(back, back.project(2, 2.05, -0.44), s, c) == 1,
           "visible back face selects carton 1");
    const int hiddenBar = redAt(back, 1.244, 1.83, .446);
    const int hiddenPaper = redAt(back, 1.77, 1.83, .444);
    expect(hiddenBar > 120 && hiddenPaper < 195,
           "carton occludes both the bar and its light label when viewed from behind");
    const auto* box = s.findPiece(1);
    expect(box && box->startX == 2 && box->currentX == 2 &&
           box->lengthScale == 2 && box->angleDegrees == 0 && s.mode == Mode::Editing,
           "camera operations preserve the edited workpiece");
}

void testOcclusionAndOutline() {
    Simulation overlap;
    overlap.removePiece(2);
    overlap.adjustStart(1, 2.75);  // #1 在 -0.75，另一只箱 #3 在 +0.75。
    overlap.addPiece(workshop::Shape::Carton);
    overlap.adjustStart(3, 5.25);
    Camera c;
    c.orbit(-128, -50);
    Frame positive(overlap, c);
    expect(positive.model[2] > 0.98 && pick(positive, positive.project(0, 2, 0), overlap, c) == 3,
           "nearer positive-X carton hides the first one");
    c.orbit(360, 0);
    Frame negative(overlap, c);
    expect(negative.model[2] < -0.98 && pick(negative, negative.project(0, 2, 0), overlap, c) == 1,
           "opposite view reverses the visible carton");

    Simulation s;
    s.removePiece(1);
    s.transformPiece(2, 4, 3);
    // 分别在两侧的浅俯角读取实际绘制像素。裸圆柱蓝色侧壁的左右边应与绿框对齐。
    for (int side = 0; side < 2; ++side) {
        c.orbit(side * 240, 0);
        Frame bare(s, c);
        Pixel mid = bare.project(0, 2.05, 0);
        const int row = height - 1 - int(mid.y);
        std::array<unsigned char, width * 3> line{};
        glReadPixels(0, row, width, 1, GL_RGB, GL_UNSIGNED_BYTE, line.data());
        int blueLeft = width, blueRight = -1;
        for (int x = 0; x < width; ++x) {
            if (line[3*x+2] - line[3*x] > 55) {
                blueLeft = std::min(blueLeft, x);
                blueRight = x;
            }
        }
        Frame outlined(s, c, width, height, 2);
        glReadPixels(0, row, width, 1, GL_RGB, GL_UNSIGNED_BYTE, line.data());
        int greenLeft = width, greenRight = -1;
        for (int x = 0; x < width; ++x) {
            if (line[3*x] < 8 && line[3*x+1] > 100 && line[3*x+2] > 90) {
                greenLeft = std::min(greenLeft, x);
                greenRight = x;
            }
        }
        const std::string tag = " in view " + std::to_string(side + 1);
        expect(blueRight - blueLeft > 40 && std::abs(blueLeft - greenLeft) < 6 &&
               std::abs(blueRight - greenRight) < 6, "green lines follow ellipse sides" + tag);
        expect(pick(outlined, {double(blueLeft + 5), mid.y, 0}, s, c) == 2 &&
               !pick(outlined, {double(blueLeft - 5), mid.y, 0}, s, c),
               "ellipse side inside and outside clicks agree with the render" + tag);
    }
}

void testFit() {
    Simulation s;
    s.transformPiece(1, 4, 6);
    s.adjustStart(1, 100);
    s.transformPiece(2, 4, 3);
    s.adjustStart(2, -100);
    Camera c;
    c.orbit(360, 32);
    c.pan(1150, -740, width, height);
    c.zoom(7);
    const Frame away(s, c);
    for (const auto& size : {std::array<int,2>{400,640}, std::array<int,2>{960,300}}) {
        c.fit(s, size[0], size[1]);
        Frame fit(s, c, size[0], size[1]);
        const std::string tag = " at " + std::to_string(fit.w) + "x" + std::to_string(fit.h);
        expect(nearlyEqual(fit.model[2], away.model[2]) && nearlyEqual(fit.model[6], away.model[6]) &&
               nearlyEqual(fit.model[10], away.model[10]), "F preserves orbit direction" + tag);
        double left = fit.w, right = 0, top = fit.h, bottom = 0;
        bool inDepth = true;
        auto include = [&](double x, double y, double z) {
            const Pixel p = fit.project(x, y, z);
            left = std::min(left, p.x); right = std::max(right, p.x);
            top = std::min(top, p.y); bottom = std::max(bottom, p.y);
            inDepth = inDepth && std::abs(p.depth) < 1;
        };
        for (int end : {-1, 1}) {
            for (int side : {-1, 1}) {
                include(end * 5.0, 1.30, side * 0.72);      // 两端滚筒
                include(end * 4.37, 0.013, side * 0.78);    // 四个外支脚
                for (double y : {1.48, 2.48})               // 横箱的八个角
                    include(s.findPiece(1)->currentX + end * .44, y, side * 1.0);
            }
        }
        for (int i = 0; i < 48; ++i) {
            const double angle = i * 2 * std::acos(-1.0) / 48;
            const double x = .8 * std::cos(angle), z = .4 * std::sin(angle);
            for (double y : {1.48, 2.62})                   // 45° 椭圆的顶底边
                include(s.findPiece(2)->currentX + (x+z)/std::sqrt(2.), y, (z-x)/std::sqrt(2.));
        }
        expect(inDepth && left > fit.w*.02 && right < fit.w*.98 &&
               top > fit.h*.02 && bottom < fit.h*.98, "equipment and both shapes have margins" + tag);
        expect(std::max((right-left)/fit.w, (bottom-top)/fit.h) > .70,
               "fit uses the equipment scale and excludes the floor grid" + tag);
        expect(pick(fit, fit.project(s.findPiece(1)->currentX, 2.48, 0), s, c) == 1 &&
               pick(fit, fit.project(s.findPiece(2)->currentX, 2.62, 0), s, c) == 2,
               "both fitted workpieces remain selectable" + tag);
        c.fit(s, fit.w, fit.h);
        Frame twice(s, c, fit.w, fit.h);
        expect(nearlyEqual(fit.projection[0], twice.projection[0]) &&
               nearlyEqual(fit.model[12], twice.model[12]) && nearlyEqual(fit.model[13], twice.model[13]),
               "fitting the same view twice is stable" + tag);
    }
    s.removePiece(1);
    s.removePiece(2);
    c.fit(s, width, height);
    Frame empty(s, c);
    const Pixel endA = empty.project(-5, 1.30, 0), endB = empty.project(5, 1.30, 0);
    expect(std::abs(endA.x - endB.x) > width*.45 && std::min(endA.x,endB.x) > 0 &&
           std::max(endA.x,endB.x) < width, "F fits equipment even on an empty belt");
    expect(!pick(empty, empty.project(0,1.48,0), s, c), "clicking an empty belt selects nothing");
}

void testLimitsAndMotion() {
    Simulation s;
    s.adjustStart(1, 5.5);
    s.transformPiece(1, 4, 0);
    Camera c;
    c.zoom(240);
    Frame close(s, c);
    c.zoom(8);
    Frame closest(s, c);
    expect(closest.projection[0] > 0 && nearlyEqual(close.projection[0], closest.projection[0]),
           "zoom in stops at a finite maximum");
    c.zoom(-480);
    Frame zoomedOut(s, c);
    c.zoom(-8);
    Frame farthest(s, c);
    expect(zoomedOut.projection[0] > 0 && zoomedOut.projection[0] < close.projection[0] &&
           nearlyEqual(zoomedOut.projection[0], farthest.projection[0]), "zoom out stops at a finite minimum");
    c.orbit(0, 2000);
    Frame high(s, c);
    c.orbit(0, -4000);
    Frame low(s, c);
    expect(high.model[6] < 1 && high.model[6] > .9 && low.model[6] > 0 && low.model[6] < .3,
           "pitch stays above ground and away from the vertical singularity");
    s.toggleRun();
    s.advance(.5);
    c.orbit(360, 50);
    c.fit(s, width, height);
    s.advance(.25);
    Frame running(s, c);
    expect(s.mode == Mode::Running && s.findPiece(1)->currentX == 2.75 &&
           pick(running, running.project(2.75,2.48,0), s, c) == 1,
           "orbit and fit preserve a running box at its current position");
    s.toggleRun();
    c.pan(40, -20, width, height);
    c.zoom(1);
    s.advance(5);
    Frame paused(s, c);
    expect(s.mode == Mode::Paused && s.findPiece(1)->currentX == 2.75 &&
           s.findPiece(2)->currentX == .75 && pick(paused, paused.project(.75,2.62,0), s, c) == 2,
           "five paused seconds and a camera change preserve both positions and allow picking");
    s.toggleRun();
    s.advance(10);
    c.fit(s, width, height);
    Frame stopped(s, c);
    expect(s.mode == Mode::Paused && s.findPiece(1)->currentX == 4 && s.findPiece(2)->currentX == 2 &&
           pick(stopped, stopped.project(4,2.48,0), s, c) == 1, "back view still stops at 4.00");
    s.reset();
    Frame reset(s, c);
    expect(s.mode == Mode::Editing && s.findPiece(1)->currentX == 2 && s.findPiece(2)->currentX == 0 &&
           s.findPiece(1)->lengthScale == 2 && s.findPiece(1)->angleDegrees == 0 &&
           pick(reset, reset.project(2,2.48,0), s, c) == 1, "R restores 2.00 in the same back view");
}
}  // namespace

int main() {
    BitmapContext renderer;
    if (!renderer.open()) {
        std::cerr << "Step 5: could not create the Windows OpenGL bitmap context\n";
        return 1;
    }
    testMouseOperations();
    testOcclusionAndOutline();
    testFit();
    testLimitsAndMotion();
    expect(glGetError() == GL_NO_ERROR, "all offscreen draws finish without OpenGL errors");
    std::cout << "Step 5: " << checks - failures << '/' << checks << " checks passed\n";
    return failures == 0 ? 0 : 1;
}
