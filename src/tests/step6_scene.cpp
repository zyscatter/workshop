#include "render_fixture.h"
#include "step6_check.h"
#include "../obj.h"

#include <algorithm>
#include <vector>

namespace {
using namespace workshop;
using namespace workshop::test;

std::vector<unsigned char> pixels(int w, int h) {
    std::vector<unsigned char> rgb(static_cast<std::size_t>(w) * h * 3);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, rgb.data());
    return rgb;
}

std::array<unsigned char,4> colorAt(const Frame& frame, const Pixel& p) {
    std::array<unsigned char,4> color{};
    glReadPixels(int(p.x), frame.h - 1 - int(p.y), 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, color.data());
    return color;
}

void testPrimitiveViews() {
    for (const Shape shape : {Shape::Cube, Shape::Sphere, Shape::Cylinder, Shape::Cone,
                              Shape::HexPrism, Shape::HexFrustum}) {
        Simulation s;
        s.pieces.clear();
        const auto id = s.addPiece(shape).value();
        s.adjustStart(id, -s.findPiece(id)->startX);
        s.transformPiece(id, 1, 2);
        Camera camera;
        for (int side = 0; side < 2; ++side) {
            if (side == 1) camera.orbit(360, 0);
            const Frame frame(s, camera, width, height, id);
            step6Expect(pick(frame, frame.project(0, 1.48 + .36, 0), s, camera) == id,
                        "front/back pick of rotated primitive keeps its id");
            const auto rgb = pixels(width, height);
            int green = 0;
            for (std::size_t i = 0; i < rgb.size(); i += 3) {
                if (rgb[i] < 8 && rgb[i+1] > 100 && rgb[i+2] > 90) ++green;
            }
            step6Expect(green > 30, "selected primitive draws its visible green outline");
        }
        step6Expect(s.removePiece(id) && s.pieces.empty(), "delete the selected primitive");
    }
}

void testWedgeView() {
    Mesh mesh;
    std::wstring error;
    const bool loaded = loadObj(std::filesystem::u8path(u8"assets/models/楔形.obj"), mesh, error);
    step6Expect(loaded, "load the independently authored wedge for drawing");
    if (!loaded) return;
    Simulation s;
    s.pieces.clear();
    const auto id = s.addImported(std::move(mesh)).value();
    s.adjustStart(id, -s.findPiece(id)->startX);
    Camera camera;
    camera.azimuthDegrees = 0;
    camera.elevationDegrees = 18;
    camera.target = {0, 1.98, 0};
    camera.zoom(4);
    const Frame frame(s, camera);
    const Pixel slope = frame.project(.30, 1.48 + 1.0 - .60/1.45, .10);
    const Pixel corner = frame.project(.83, 1.48 + .91, .15);
    const auto slopeColor = colorAt(frame, slope), cornerColor = colorAt(frame, corner);
    step6Expect(pick(frame, slope, s, camera) == id, "sloping face hits the wedge");
    step6Expect(!pick(frame, corner, s, camera), "empty corner inside the wedge bounds misses");
    s.removePiece(id);
    const Frame empty(s, camera);
    step6Expect(slopeColor != colorAt(empty, slope) && cornerColor == colorAt(empty, corner),
                "wedge covers only the sloping probe in the actual color buffer");
}

void testBakedView() {
    Simulation s;
    s.pieces.clear();
    const auto id = s.addPiece(Shape::HexFrustum).value();
    s.adjustStart(id, 2 - s.findPiece(id)->startX);
    s.transformPiece(id, 2, 2);
    const Workpiece& piece = *s.findPiece(id);
    Mesh baked = piece.geometry();
    for (auto& v : baked.vertices) v = piece.transformedVertex(v);
    Camera camera;
    camera.target = {2, 1.98, 0};
    camera.zoom(4);
    Frame original(s, camera);
    const auto before = pixels(width, height);
    s.removePiece(id);
    const auto restored = s.addImported(std::move(baked)).value();
    s.adjustStart(restored, 2 - s.findPiece(restored)->startX);
    Frame loaded(s, camera);
    const auto after = pixels(width, height);
    int changed = 0;
    for (std::size_t i = 0; i < before.size(); i += 3) {
        if (!std::equal(before.begin()+i, before.begin()+i+3, after.begin()+i)) ++changed;
    }
    step6Expect(changed < 20, "baking the frustum preserves its drawn silhouette and face lighting");
    step6Expect(pick(loaded, loaded.project(2, 2.48, 0), s, camera) == restored,
                "the baked frustum remains selectable at the same place");
}

void testDepthRange() {
    Simulation s;
    s.pieces.clear();
    Mesh mesh = primitiveMesh(Shape::Cube);
    for (auto& v : mesh.vertices) v[2] += 260;
    const auto id = s.addImported(std::move(mesh)).value();
    Camera camera;
    camera.azimuthDegrees = 0;
    camera.elevationDegrees = 5;
    camera.fit(s, width, height);
    const Frame fitted(s, camera);
    const Pixel front = fitted.project(s.findPiece(id)->currentX, 1.98, 260.5);
    const auto faceColor = colorAt(fitted, front);
    step6Expect(front.x > 0 && front.x < width && front.y > 0 && front.y < height &&
                std::abs(front.depth) < 1 && pick(fitted, front, s, camera) == id,
                "F and picking include a mesh beyond the original camera depth range");
    s.removePiece(id);
    const Frame empty(s, camera);
    step6Expect(faceColor != colorAt(empty, front), "distant imported face is actually drawn");
}
}  // namespace

void testStep6Scene() {
    workshop::test::BitmapContext context;
    const bool ready = context.open();
    step6Expect(ready, "open an offscreen OpenGL drawing context");
    if (!ready) return;
    testPrimitiveViews();
    testWedgeView();
    testBakedView();
    testDepthRange();
    step6Expect(glGetError() == GL_NO_ERROR, "mesh drawing and reading pixels finish without GL errors");
}
