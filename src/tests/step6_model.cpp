#include "../simulation.h"
#include "step6_check.h"

#include <map>
#include <string>

namespace {
using namespace workshop;
using Point = std::array<double, 3>;

bool near(double a, double b) { return std::abs(a - b) < 1e-9; }

// 每条无向边应由两片三角形反向经过，可同时发现孔、重叠面和局部反绕。
bool closedMesh(const Mesh& mesh) {
    if (mesh.triangles.empty()) return false;
    std::map<std::pair<std::size_t, std::size_t>, std::pair<int, int>> edges;
    double sixTimesVolume = 0;
    for (const auto& face : mesh.triangles) {
        for (std::size_t index : face) {
            if (index >= mesh.vertices.size()) return false;
        }
        const Point& a = mesh.vertices[face[0]];
        const Point& b = mesh.vertices[face[1]];
        const Point& c = mesh.vertices[face[2]];
        const Point ab{b[0]-a[0], b[1]-a[1], b[2]-a[2]};
        const Point ac{c[0]-a[0], c[1]-a[1], c[2]-a[2]};
        const Point normal{ab[1]*ac[2]-ab[2]*ac[1], ab[2]*ac[0]-ab[0]*ac[2], ab[0]*ac[1]-ab[1]*ac[0]};
        if (!(std::hypot(normal[0], normal[1], normal[2]) > 1e-12)) return false;
        sixTimesVolume += a[0]*normal[0] + a[1]*normal[1] + a[2]*normal[2];
        for (std::size_t i = 0; i < 3; ++i) {
            const std::size_t from = face[i], to = face[(i+1)%3];
            auto& [count, signedCount] = edges[std::minmax(from, to)];
            ++count;
            signedCount += from < to ? 1 : -1;
        }
    }
    for (const auto& entry : edges) {
        if (entry.second != std::make_pair(2, 0)) return false;
    }
    return sixTimesVolume > 0;
}

Point dimensions(const Mesh& mesh) {
    Point lo = mesh.vertices.front(), hi = lo;
    for (const Point& p : mesh.vertices) {
        for (int axis = 0; axis < 3; ++axis) {
            lo[axis] = std::min(lo[axis], p[axis]);
            hi[axis] = std::max(hi[axis], p[axis]);
        }
    }
    return {hi[0]-lo[0], hi[1]-lo[1], hi[2]-lo[2]};
}

std::size_t ringCorners(const Mesh& mesh, double y, double radius) {
    return static_cast<std::size_t>(std::count_if(mesh.vertices.begin(), mesh.vertices.end(),
        [&](const Point& p) { return near(p[1], y) && near(std::hypot(p[0], p[2]), radius); }));
}

void testPrimitiveMeshes() {
    const std::pair<Shape, const char*> shapes[] = {
        {Shape::Cube, "cube"}, {Shape::Sphere, "sphere"}, {Shape::Cylinder, "cylinder"},
        {Shape::Cone, "cone"}, {Shape::HexPrism, "hex prism"}, {Shape::HexFrustum, "hex frustum"},
        {Shape::Carton, "legacy carton"}
    };
    for (const auto& [shape, name] : shapes) {
        const Mesh& mesh = primitiveMesh(shape);
        step6Expect(closedMesh(mesh), (std::string(name) + " has a closed outward triangle mesh").c_str());
        Simulation s;
        const auto id = s.addPiece(shape);
        const auto* item = id ? s.findPiece(*id) : nullptr;
        step6Expect(item && item->geometry().vertices == mesh.vertices && s.removePiece(*id),
                    (std::string(name) + " can be added, selected by id and deleted").c_str());
    }
    const auto cube = dimensions(primitiveMesh(Shape::Cube));
    step6Expect(cube == Point{1,1,1} && dimensions(primitiveMesh(Shape::Carton))[2] < 1,
                "cube has equal sides and remains distinct from the old carton");
    const auto sphere = dimensions(primitiveMesh(Shape::Sphere));
    step6Expect(near(sphere[0],1) && near(sphere[1],1) && near(sphere[2],1), "sphere radii agree");
    const Mesh& cone = primitiveMesh(Shape::Cone);
    step6Expect(ringCorners(cone,0,.55) == 48 && ringCorners(cone,1.12,0) == 1, "cone has a single apex");
    const Mesh& prism = primitiveMesh(Shape::HexPrism);
    step6Expect(ringCorners(prism,0,.60) == 6 && ringCorners(prism,1,.60) == 6, "hex prism has two equal rings");
    const Mesh& frustum = primitiveMesh(Shape::HexFrustum);
    step6Expect(ringCorners(frustum,0,.60) == 6 && ringCorners(frustum,1,.32) == 6,
                "hex frustum has a smaller six-sided top");
}

void testAsymmetricPlacement() {
    Simulation s;
    s.removePiece(1);
    s.removePiece(2);
    Mesh offset = primitiveMesh(Shape::Cube);
    for (auto& p : offset.vertices) p[0] += 1.20;  // 相对原点占用 [0.70,1.70]。
    const auto id = s.addImported(offset);
    if (!id) { step6Expect(false, "offset model can be placed"); return; }
    step6Expect(near(s.findPiece(*id)->startX, -5.70), "off-center model puts its actual left vertex at -5");
    const auto neighbor = s.addPiece(Shape::Cube);
    step6Expect(neighbor && near(s.findPiece(*neighbor)->startX, -3.50), "neighbor starts at asymmetric right edge");
    s.adjustStart(*id, 5.70);
    step6Expect(s.transformPiece(*id,0,12) == TransformResult::Applied, "asymmetric model rotates at the origin");
    const auto extent = s.findPiece(*id)->xOffsets();
    step6Expect(near(extent.first,-1.70) && near(extent.second,-.70), "180 degrees exchanges uneven sides");
    s.adjustStart(*id, 100);
    step6Expect(near(s.findPiece(*id)->startX,5.70), "right bound uses the actual rotated right endpoint");
    step6Expect(s.transformPiece(*id,1,12) == TransformResult::OutOfBounds &&
                s.findPiece(*id)->angleDegrees == 180 && s.findPiece(*id)->lengthScale == 1,
                "rejected transform keeps angle and scale together");
    s.adjustStart(*id,-editStep);
    step6Expect(near(s.findPiece(*id)->startX,5.50), "inward arrow snaps to the interior quarter-step");
    s.adjustStart(*id,-100);
    step6Expect(near(s.findPiece(*id)->startX,-3.30), "left bound follows rotated left endpoint");
    s.adjustStart(*id,editStep);
    step6Expect(near(s.findPiece(*id)->startX,-3.25), "inward arrow at left chooses next interior step");
    Mesh tooWide = offset;
    for (auto& p : tooWide.vertices) p[0] *= 12;
    step6Expect(!s.addImported(std::move(tooWide)) && s.pieces.size() == 2 && near(s.findPiece(*id)->startX,-3.25),
                "oversize import keeps existing pieces intact");
    const auto next = s.addPiece(Shape::Cube);
    step6Expect(neighbor && next && *next == *neighbor + 1, "failed import does not consume an id");
}

void testCylinderRoundTrips() {
    for (int quarter = 2; quarter <= 8; ++quarter) {
        const double scale = quarter * .25;
        bool consistent = true;
        for (int angle = 0; angle < 360; angle += 15) {
            Workpiece source{1,Shape::Cylinder,0};
            source.lengthScale = scale;
            source.angleDegrees = angle;
            const Mesh& local = source.geometry();
            Mesh baked = local;
            for (auto& point : baked.vertices) point = source.transformedVertex(point);
            const auto rotation = yRotation(angle);
            const double radius = cylinderRadius * std::hypot(scale*rotation.cosine, rotation.sine);
            Simulation restored;
            restored.removePiece(1);
            restored.removePiece(2);
            const auto id = restored.addImported(std::move(baked));
            if (!id) { consistent = false; continue; }
            restored.toggleRun();
            restored.advance(20);
            const Workpiece* imported = restored.findPiece(*id);
            const auto [left, right] = imported->xOffsets();
            consistent = consistent && &local == &source.geometry() && local.vertices.size() <= 4*98 + 2 &&
                near(left, -radius) && near(right, radius) && near(imported->currentX,source.centerLimit()) &&
                restored.atEnd();
        }
        const std::string label = "cylinder baked to mesh matches analytic limits at 24 angles, scale " +
                                  std::to_string(scale);
        step6Expect(consistent, label.c_str());
    }
}

void testFrustumRun() {
    Simulation s;
    s.removePiece(1);
    s.removePiece(2);
    const auto id = s.addPiece(Shape::HexFrustum);
    if (!id) { step6Expect(false, "frustum available for running"); return; }
    s.adjustStart(*id, 2.0 - s.findPiece(*id)->startX);
    s.transformPiece(*id,2,2);
    const auto* frustum = s.findPiece(*id);
    const double farX = .60 * 1.50 * std::sqrt(3.0) / 2.0;
    const auto bounds = frustum->xOffsets();
    step6Expect(near(bounds.first,-farX) && near(bounds.second,farX), "stretched rotated frustum uses its six vertices");
    const Point tip = frustum->transformedVertex({.6,0,0});
    step6Expect(near(tip[0],farX) && near(tip[2],-.45) && tip[1] == 0, "baked vertex has scale and yaw without belt position");
    const auto passenger = s.addPiece(Shape::Sphere);
    if (!passenger) { step6Expect(false, "sphere available to travel with frustum"); return; }
    const double sphereStart = s.findPiece(*passenger)->startX;
    s.toggleRun();
    s.advance(1);
    step6Expect(s.mode == Mode::Running && near(s.findPiece(*id)->currentX,3), "frustum runs from its own start");
    step6Expect(!s.addImported(primitiveMesh(Shape::Cube)), "import is restricted to editing mode");
    s.toggleRun();
    s.advance(10);
    step6Expect(near(s.findPiece(*id)->currentX,3), "frustum waits while paused");
    s.toggleRun();
    s.advance(20);
    const double stop = beltHalfLength - farX;
    step6Expect(s.mode == Mode::Paused && near(s.findPiece(*id)->currentX, stop) &&
                near(s.findPiece(*passenger)->currentX, sphereStart+stop-2), "lead frustum stops every piece at its actual tip");
    s.reset();
    frustum = s.findPiece(*id);
    step6Expect(frustum->startX == 2 && frustum->currentX == 2 && frustum->angleDegrees == 30 &&
                frustum->lengthScale == 1.5, "reset restores position and retains the frustum pose");
}
}  // namespace

void testStep6Model() {
    testPrimitiveMeshes();
    testAsymmetricPlacement();
    testCylinderRoundTrips();
    testFrustumRun();
}
