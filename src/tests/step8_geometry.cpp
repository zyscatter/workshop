#include "../obj.h"
#include "../shadow.h"
#include "step8_check.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace {
using namespace workshop;
using Vec3 = std::array<double, 3>;
using Triangle = std::array<Vec3, 3>;
using Polygons = std::vector<ShadowPolygon>;

Simulation triangleScene(const Triangle& corners) {
    Mesh mesh;
    mesh.vertices.assign(corners.begin(), corners.end());
    mesh.triangles.push_back({0,1,2});
    Simulation scene;
    scene.pieces = {{3,Shape::Imported,0}};
    scene.pieces.front().importedGeometry = std::make_shared<const Mesh>(std::move(mesh));
    return scene;
}

bool hasCorner(const Polygons& polygons, double x, double z) {
    for (const auto& polygon : polygons) {
        for (const auto& p : polygon)
            if (std::abs(p[0]-x) < 1e-10 && std::abs(p[1]-z) < 1e-10) return true;
    }
    return false;
}

bool covers(const Polygons& polygons, double x, double z) {
    for (const auto& polygon : polygons) {
        bool clockwise = false, counterclockwise = false;
        auto a = polygon.back();
        for (const auto& b : polygon) {
            const double side = (b[0]-a[0])*(z-a[1]) - (b[1]-a[1])*(x-a[0]);
            clockwise |= side < -1e-10;
            counterclockwise |= side > 1e-10;
            a = b;
        }
        if (!(clockwise && counterclockwise)) return true;
    }
    return false;
}

bool insideBelt(const Polygons& polygons) {
    for (const auto& polygon : polygons) {
        if (polygon.size() < 3) return false;
        for (const auto& p : polygon) {
            if (!std::isfinite(p[0]) || !std::isfinite(p[1]) ||
                std::abs(p[0]) > beltSurfaceHalfX || std::abs(p[1]) > beltSurfaceHalfZ) return false;
        }
    }
    return true;
}

// 独立参照：从带面上的探针向灯发射一条有限线段，直接与三维三角面求交。
// 这里只验证探针是否被物体挡住，不调用正向的齐次投影或带边裁切代码。
bool segmentHitsTriangle(const Vec3& origin, const Vec3& lamp, const Triangle& triangle) {
    const auto subtract = [](const Vec3& a, const Vec3& b) -> Vec3 {
        return {a[0]-b[0], a[1]-b[1], a[2]-b[2]};
    };
    const auto cross = [](const Vec3& a, const Vec3& b) -> Vec3 {
        return {a[1]*b[2]-a[2]*b[1], a[2]*b[0]-a[0]*b[2], a[0]*b[1]-a[1]*b[0]};
    };
    const auto dot = [](const Vec3& a, const Vec3& b) {
        return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];
    };
    const auto ray = subtract(lamp,origin);
    const auto edge1 = subtract(triangle[1],triangle[0]), edge2 = subtract(triangle[2],triangle[0]);
    const auto p = cross(ray,edge2);
    const double det = dot(edge1,p);
    if (std::abs(det) < 1e-13) return false;
    const auto delta = subtract(origin,triangle[0]);
    const auto q = cross(delta,edge1);
    const double u = dot(delta,p)/det, v = dot(ray,q)/det, t = dot(edge2,q)/det;
    return u >= 0 && v >= 0 && u+v <= 1 && t >= 0 && t < 1;
}

void testExactProjection() {
    const Triangle elevated{{{-.5,1,-.1},{0,1,-.1},{0,1,.2}}};
    auto scene = triangleScene(elevated);
    Light light{{-2,beltSurfaceY+2,0},1};
    const auto right = beltShadowPolygons(scene,light);
    step8Expect(right.size() == 1 && right[0].size() == 3 && hasCorner(right,1,-.2) &&
                hasCorner(right,2,-.2) && hasCorner(right,2,.4),
                "point light doubles a triangle at half light height, as predicted by similar triangles");
    step8Expect(covers(right,1.8,.01) && !covers(right,1.05,.33),
                "the projected triangle covers its interior and leaves the empty bounding-box corner lit");
    light.position[0] = 2;
    const auto left = beltShadowPolygons(scene,light);
    step8Expect(covers(left,-2.2,.01) && !covers(left,1.8,.01),
                "switching lamp side moves the shadow to the opposite side");
    auto floor = triangleScene({{{0,0,0},{.2,0,0},{0,0,.3}}});
    auto& piece = floor.pieces.front();
    piece.startX = -1;
    piece.currentX = .75;
    piece.lengthScale = 2;
    piece.angleDegrees = 90;
    const auto contact = beltShadowPolygons(floor,light);
    step8Expect(hasCorner(contact,.75,0) && hasCorner(contact,.75,-.4) && hasCorner(contact,1.05,0),
                "contact vertices use local stretch, yaw and current belt position exactly once");
    light.intensity = 0;
    step8Expect(beltShadowPolygons(scene,light).empty(), "zero direct light creates no cast shadow");
    light.intensity = 1;
    light.position[1] = beltSurfaceY;
    step8Expect(beltShadowPolygons(scene,light).empty(), "lamp on the belt does not cast onto the upward surface");
    light.position[1] -= 1;
    step8Expect(beltShadowPolygons(scene,light).empty(), "lamp below the belt creates no cast shadow");
    scene.pieces.clear();
    step8Expect(beltShadowPolygons(scene,Light{}).empty(), "empty belt has no caster polygons");
}

void testBeltEdgesAndHorizon() {
    const Light high{{0,beltSurfaceY+2,0},1};
    const auto oversize = triangleScene({{{-20,0,-3},{20,0,-3},{0,0,6}}});
    const auto cropped = beltShadowPolygons(oversize,high);
    step8Expect(cropped.size() == 1 && cropped.front().size() == 4 && insideBelt(cropped),
                "a triangle wider than the belt clips to one finite quadrilateral");
    step8Expect(hasCorner(cropped,-4.82,-.72) && hasCorner(cropped,4.82,-.72) &&
                hasCorner(cropped,-4.82,.72) && hasCorner(cropped,4.82,.72),
                "the four shadow clipping corners are exactly the flat belt ends and sides");
    const auto outside = triangleScene({{{4.83,0,-.2},{4.99,0,-.2},{4.99,0,.2}}});
    step8Expect(beltShadowPolygons(outside,high).empty(), "the roller gap from 4.82 to 5 receives no shadow");
    const auto below = triangleScene({{{0,-.1,0},{1,-.2,0},{.5,-.4,.5}}});
    step8Expect(beltShadowPolygons(below,high).empty(), "a triangle below the receiver cannot block its light");
    const Triangle panel{{{-.8,0,-.45},{.6,0,-.2},{.15,1.25,.6}}};
    struct LampCase { double height; const char* description; };
    constexpr LampCase cases[]{
        {.6, "triangle crossing lamp height matches 2263 independent light segments"},
        {1.25, "one vertex at lamp height matches 2263 independent light segments"},
        {1.25-1e-11, "vertex just above the lamp matches 2263 independent light segments"},
        {1.25+1e-11, "vertex just below the lamp matches 2263 independent light segments"},
        {.000001, "light grazing the belt keeps finite polygons and matches 2263 independent light segments"}
    };
    const auto crossing = triangleScene(panel);
    for (const auto& trial : cases) {
        const double h = trial.height;
        const Light light{{-.5,beltSurfaceY+h,.14},1};
        const auto polygons = beltShadowPolygons(crossing,light);
        bool match = insideBelt(polygons);
        int hits = 0;
        for (int ix=0; ix<73; ++ix) for (int iz=0; iz<31; ++iz) {
            const double x = -4.82 + (ix+.411)*9.64/73, z = -.72 + (iz+.397)*1.44/31;
            const bool hit = segmentHitsTriangle({x,0,z},{-.5,h,.14},panel);
            hits += hit;
            match &= hit == covers(polygons,x,z);
        }
        // 极低的灯仅照得到接触线附近，采样网格可以全部落在亮区。
        step8Expect(match && (h < .00001 || hits > 0), trial.description);
    }
    const auto entirelyAbove = triangleScene({{{0,2.2,0},{1,2.3,0},{0,2.1,.4}}});
    step8Expect(beltShadowPolygons(entirelyAbove,high).empty(), "triangles entirely above the lamp are not mirrored");
}

void testMotionAndImportedShadow() {
    Simulation s;
    s.pieces = {{3,Shape::HexFrustum,-1}};
    s.transformPiece(3,2,2);
    const Light left{{-4,8,0},1}, right{{4,8,0},1};
    const auto start = beltShadowPolygons(s,left);
    s.toggleRun();
    s.advance(1);
    s.toggleRun();
    const auto paused = beltShadowPolygons(s,left);
    s.advance(5);
    step8Expect(s.findPiece(3)->currentX == 0 && start != paused && paused == beltShadowPolygons(s,left),
                "running moves the frustum shadow and pause holds all its projected coordinates");
    const auto swapped = beltShadowPolygons(s,right);
    step8Expect(paused != swapped && s.findPiece(3)->currentX == 0 && s.mode == Mode::Paused,
                "changing the lamp while paused moves only the cast shadow");
    s.toggleRun();
    s.advance(10);
    const auto end = beltShadowPolygons(s,left);
    step8Expect(std::abs(s.findPiece(3)->currentX - (5-.6*1.5*std::cos(meshPi/6))) < 1e-10 &&
                insideBelt(end) && covers(end,4.819,.04),
                "lead frustum stops at 4.22 while its shadow reaches the flat end at 4.82");
    s.reset();
    step8Expect(s.findPiece(3)->currentX == -1 && start == beltShadowPolygons(s,left),
                "reset returns the shadow and the workpiece to their original positions exactly");
    Mesh mesh;
    std::wstring error;
    const bool loaded = loadObj(std::filesystem::u8path(u8"assets/models/楔形.obj"),mesh,error);
    step8Expect(loaded, "load the hand-authored OBJ for geometric shadow checks");
    if (!loaded) return;
    s.pieces.clear();
    const auto id = s.addImported(std::move(mesh)).value();
    s.adjustStart(id,-s.findPiece(id)->startX);
    const auto wedgeLeft = beltShadowPolygons(s,left), wedgeRight = beltShadowPolygons(s,right);
    // 从 +X 向左照，高背在 x=-.30 处投出向左的影子；右侧低尖仍贴在带上。
    step8Expect(!covers(wedgeLeft,-.7,0) && covers(wedgeRight,-.7,0) && covers(wedgeLeft,1.0,0) &&
                covers(wedgeRight,1.0,0), "the asymmetrical wedge casts its tall edge away from the light");
}
} // namespace

void testStep8Geometry() {
    testExactProjection();
    testBeltEdgesAndHorizon();
    testMotionAndImportedShadow();
}
