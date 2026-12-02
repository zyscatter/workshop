#include "render_fixture.h"
#include "step7_check.h"
#include "../obj.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <vector>

namespace {
using namespace workshop;
using namespace workshop::test;
using Point = std::array<double, 3>;
using Rgb = std::array<unsigned char, 4>;
constexpr double beltTop = 1.48;

Rgb sample(const Frame& frame, const Point& point) {
    const auto p = frame.project(point[0], point[1], point[2]);
    Rgb rgba{};
    glReadPixels(int(std::floor(p.x)), frame.h - 1 - int(std::floor(p.y)),
                 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
    return rgba;
}

Point worldPoint(const Workpiece& piece, const Point& local) {
    Point world = piece.transformedVertex(local);
    world[0] += piece.currentX;
    world[1] += beltTop;
    return world;
}

void testLightAndFinish() {
    Simulation s;
    Workpiece f{3, Shape::HexFrustum, 0};
    f.appearance.color = std::array<unsigned char, 3>{120, 120, 120};
    s.pieces = {f};
    Camera c;
    c.target = {0, 1.9, 0};
    c.zoom(3);
    const Frame frame(s, c);
    const Point panel{.345, beltTop + .5, .46 * std::sqrt(3.0) / 4};
    const Point belt{1.4, beltTop, .35};
    Light left, right;
    right.position[0] = 4;
    drawScene(width, height, s, {}, c, left);
    const auto fromLeft = sample(frame, panel);
    drawScene(width, height, s, {}, c, right);
    const auto fromRight = sample(frame, panel), beltBright = sample(frame, belt);
    step7Expect(fromRight[0] > fromLeft[0] + 15, "moving the lamp right lights the right-facing frustum panel");
    Light dim = right;
    dim.intensity = .25;
    drawScene(width, height, s, {}, c, dim);
    step7Expect(sample(frame, panel)[0] + 12 < fromRight[0], "lower intensity darkens the same workpiece surface");
    step7Expect(sample(frame, belt)[0] + 5 < beltBright[0], "the same lamp also changes the exposed belt surface");

    c.orbit(-24, 6);
    const Frame orbited(s, c);
    drawScene(width, height, s, {}, c, right);
    const int orbitRed = sample(orbited, panel)[0];
    step7Expect(std::abs(orbitRed - fromRight[0]) <= 3, "orbit preserves diffuse brightness at a fixed world point");
    GLfloat eyeLight[4]{};
    glGetLightfv(GL_LIGHT0, GL_POSITION, eyeLight);
    bool transformed = std::abs(eyeLight[3] - 1) < 1e-5;
    for (int i = 0; i < 3; ++i) {
        const double expected = orbited.model[i]*4 + orbited.model[4+i]*8 +
                                orbited.model[8+i]*4 + orbited.model[12+i];
        transformed = transformed && std::abs(eyeLight[i] - expected) < 1e-4;
    }
    step7Expect(transformed, "OpenGL point light equals the camera transform of its world coordinates");

    // 相机从 +Z 向下观察。灯放在顶面相对视线的反射方向，以固定像素比较两种光泽。
    c.azimuthDegrees = 0;
    c.elevationDegrees = 30;
    const Frame mirrorView(s, c);
    Light mirror;
    mirror.position = {0, beltTop + 5, -4 * std::sqrt(3.0)};
    const Point top{0, beltTop + 1, 0};
    drawScene(width, height, s, {}, c, mirror);
    const auto matte = sample(mirrorView, top);
    s.pieces.front().appearance.finish = Finish::Glossy;
    drawScene(width, height, s, {}, c, mirror);
    const auto glossy = sample(mirrorView, top);
    step7Expect(glossy[0] > matte[0] + 45 && glossy[1] > matte[1] + 45 && glossy[2] > matte[2] + 45,
                "switching one frustum to glossy produces a white highlight on its top");
    std::cout << "Frustum panel R (left/right/during orbit): " << int(fromLeft[0]) << '/' << int(fromRight[0])
              << '/' << orbitRed << "; top R (matte/glossy): " << int(matte[0]) << '/' << int(glossy[0]) << '\n';
}

void testTransformedHighlights() {
    // 直接从变换后的三个顶点重算法线，给缩放矩阵的逆转置法线提供独立参照。
    Simulation s;
    Workpiece f{3, Shape::HexFrustum, 0};
    f.lengthScale = 1.5;
    f.angleDegrees = 30;
    f.appearance.finish = Finish::Glossy;
    s.pieces = {f};
    Camera c;
    c.target = {0, 2, 0};
    c.zoom(3);
    Light light{{4, 5, 2}, 1.25};
    auto render = [&] {
        drawScene(width, height, s, {}, c, light);
        std::vector<unsigned char> pixels(width * height * 4);
        glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        return pixels;
    };
    const auto transformed = render();
    Mesh baked = f.geometry();
    for (auto& vertex : baked.vertices) vertex = f.transformedVertex(vertex);
    s.pieces.clear();
    const auto restored = s.addImported(std::move(baked)).value();
    s.adjustStart(restored, -s.findPiece(restored)->startX);
    s.setAppearance(restored, f.appearance);
    const auto reference = render();
    int mismatches = 0;
    for (std::size_t i = 0; i < reference.size(); i += 4) {
        for (int channel = 0; channel < 3; ++channel) {
            if (std::abs(int(transformed[i+channel]) - reference[i+channel]) > 3) {
                ++mismatches;
                break;
            }
        }
    }
    step7Expect(mismatches < 20, "nonuniformly scaled and rotated gloss matches normals from transformed triangle vertices");
}

void testMovingStripes() {
    Simulation s;
    Workpiece f{3, Shape::HexFrustum, -.5};
    f.appearance.color = std::array<unsigned char,3>{200, 200, 200};
    f.appearance.pattern = Pattern::Stripes;
    s.pieces = {f};
    Camera c;
    c.target = {0, beltTop + .8, 0};
    c.elevationDegrees = 60;
    c.zoom(4);
    Light ambient;
    ambient.intensity = 0;
    const Point dark{.02,1,.032}, bright{.02,1,.12}, densityProbe{.02,1,.18};
    auto redAt = [&](const Frame& frame, const Point& local) {
        return int(sample(frame, worldPoint(s.pieces.front(), local))[0]);
    };
    const Frame initial(s, c);
    drawScene(width, height, s, {}, c, ambient);
    const int originalDark = redAt(initial, dark), originalBright = redAt(initial, bright);
    step7Expect(originalBright > originalDark + 45, "two interior points of the frustum top show dark and light stripes");
    const int before = redAt(initial, densityProbe);
    s.pieces.front().appearance.repeats = 3;
    drawScene(width, height, s, {}, c, ambient);
    step7Expect(redAt(initial, densityProbe) + 45 < before, "a point moves into a dark band when repeat count increases");
    s.pieces.front().appearance.repeats = 2;
    s.transformPiece(3, 2, 2);
    s.toggleRun();
    s.advance(.8);
    s.toggleRun();
    c.orbit(360, 0);
    const Frame moved(s, c);
    drawScene(width, height, s, {}, c, ambient);
    step7Expect(std::abs(redAt(moved, dark) - originalDark) < 5 &&
                std::abs(redAt(moved, bright) - originalBright) < 5,
                "the same local bands follow stretching, 30-degree yaw, motion and a half orbit");
    s.pieces.front().appearance.color = std::array<unsigned char,3>{220, 50, 60};
    drawScene(width, height, s, {}, c, ambient);
    const auto recolored = sample(moved, worldPoint(s.pieces.front(), bright));
    step7Expect(recolored[0] > 3 * recolored[1] && recolored[0] > 3 * recolored[2],
                "texture modulates the chosen base color");
    drawScene(width, height, s, 3, c, ambient);
    std::vector<unsigned char> pixels(width * height * 4);
    glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    int green = 0;
    for (std::size_t i = 0; i < pixels.size(); i += 4) {
        if (pixels[i] < 8 && pixels[i+1] > 100 && pixels[i+2] > 90) ++green;
    }
    step7Expect(green > 50, "selected textured workpiece still draws a green contour with the lamp off");
}

void testImportedChecker() {
    Mesh mesh;
    std::wstring error;
    const bool loaded = loadObj(std::filesystem::u8path(u8"assets/models/楔形.obj"), mesh, error);
    step7Expect(loaded, "load hand-authored OBJ wedge for checker rendering");
    if (!loaded) return;
    Simulation s;
    s.pieces.clear();
    const auto id = s.addImported(std::move(mesh)).value();
    auto& wedge = s.pieces.front();
    s.adjustStart(id, -wedge.startX);
    wedge.appearance.color = std::array<unsigned char, 3>{200,200,200};
    Camera c;
    c.azimuthDegrees = 0;
    c.elevationDegrees = 12;
    c.target = {0, 1.92, 0};
    c.zoom(4);
    Light ambient;
    ambient.intensity = 0;
    const Frame view(s, c);
    const Point dark{.10,beltTop+.10,.45}, bright{.36,beltTop+.10,.45};
    drawScene(width, height, s, {}, c, ambient);
    const int plain = sample(view, dark)[0];
    wedge.appearance.pattern = Pattern::Checker;
    wedge.appearance.repeats = 1;
    drawScene(width, height, s, {}, c, ambient);
    const int checked = sample(view, dark)[0];
    step7Expect(checked + 45 < plain && std::abs(sample(view, bright)[0] - plain) < 5,
                "two adjacent checker cells appear on the imported wedge without OBJ UVs");
    std::cout << "Wedge face R (plain/dark checker): " << plain << '/' << checked << '\n';
}
}

void testStep7Scene() {
    BitmapContext context;
    const bool ready = context.open();
    step7Expect(ready, "open OpenGL bitmap context for lighting and material measurements");
    if (!ready) return;
    testLightAndFinish();
    testTransformedHighlights();
    testMovingStripes();
    testImportedChecker();
    step7Expect(glGetError() == GL_NO_ERROR, "lighting, texture and contour drawing complete without OpenGL errors");
}
