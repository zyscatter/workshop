#include "render_fixture.h"
#include "step8_check.h"
#include "../obj.h"
#include "../shadow.h"

#include <iostream>
#include <vector>

namespace {
using namespace workshop;
using namespace workshop::test;
using Rgba = std::array<GLubyte,4>;

Camera beltCamera(double x = 0) {
    Camera c;
    c.target = {x,beltSurfaceY,0};
    c.azimuthDegrees = 0;
    c.elevationDegrees = 83;
    c.magnification = 2.5;
    return c;
}

std::vector<Rgba> render(const Simulation& s, const Camera& c, const Light& lamp, bool shadows) {
    drawScene(width,height,s,{},c,lamp,shadows);
    std::vector<Rgba> pixels(width*height);
    glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
    return pixels;
}

Rgba sample(const std::vector<Rgba>& pixels, const Frame& frame, double x, double z,
            double y = beltSurfaceY) {
    const auto p = frame.project(x,y,z);
    return pixels.at((height-1-int(std::floor(p.y)))*width + int(std::floor(p.x)));
}

void testPausedLights() {
    Simulation s;
    s.pieces = {{3,Shape::HexFrustum,-1}};
    s.transformPiece(3,2,2);
    s.toggleRun();
    s.advance(1);
    s.toggleRun();
    Camera c = beltCamera();
    Frame frame(s,c);
    Light left, right;
    right.position[0] = 4;
    const auto leftPlain = render(s,c,left,false), leftShadow = render(s,c,left,true);
    const auto rightPlain = render(s,c,right,false), rightShadow = render(s,c,right,true);
    auto differenceAt = [&](const std::vector<Rgba>& lit, const std::vector<Rgba>& shaded, double x) {
        return int(sample(lit,frame,x,-.45)[0]) - sample(shaded,frame,x,-.45)[0];
    };
    const int east = differenceAt(leftPlain,leftShadow,.90), west = differenceAt(rightPlain,rightShadow,-.90);
    step8Expect(east > 6 && differenceAt(leftPlain,leftShadow,-.90) == 0,
                "left lamp darkens only the east bare-belt probe at fixed lighting");
    step8Expect(west > 6 && differenceAt(rightPlain,rightShadow,.90) == 0,
                "right lamp darkens only the west bare-belt probe at fixed lighting");
    step8Expect(sample(leftPlain,frame,0,0,beltSurfaceY+1) ==
                sample(leftShadow,frame,0,0,beltSurfaceY+1), "the workpiece top keeps its own lighting");
    step8Expect(!pick(frame,frame.project(.90,beltSurfaceY,-.45),s,c) &&
                pick(frame,frame.project(0,beltSurfaceY+1,0),s,c) == 3,
                "a hit on the shadow clears selection while the frustum top remains pickable");
    const auto restored = render(s,c,left,true);
    step8Expect(s.mode == Mode::Paused && restored == leftShadow,
                "moving the paused lamp away and back restores every pixel");
    auto duplicate = s.pieces.front();
    duplicate.id = 4;
    s.pieces.push_back(duplicate);
    step8Expect(render(s,c,left,true) == leftShadow, "two coincident workpieces cast one shadow at every pixel");
    s.pieces.pop_back();
    s.toggleRun();
    s.advance(1);
    const auto movedPlain = render(s,c,left,false), movedShadow = render(s,c,left,true);
    step8Expect(s.pieces.front().currentX == 1 && differenceAt(movedPlain,movedShadow,.90) == 0 &&
                differenceAt(movedPlain,movedShadow,1.90) > 6,
                "the projected footprint advances with the running frustum");
    const int litRed = sample(leftPlain,frame,.90,-.45)[0];
    std::cout << "Bare-belt east/west red under left/right lamps: " << litRed << " -> " << litRed-east
              << ", " << int(sample(rightPlain,frame,-.90,-.45)[0]) << " -> "
              << int(sample(rightShadow,frame,-.90,-.45)[0]) << '\n';
}

void testMarkingsAndEdges() {
    Simulation s;
    s.pieces = {{3,Shape::Cube,-.70}};
    Camera c = beltCamera();
    Frame frame(s,c);
    Light lamp{{-4,8,0},1};
    const auto lit = render(s,c,lamp,false), shaded = render(s,c,lamp,true);
    const auto arrow = sample(lit,frame,.12,0,beltSurfaceY+.006);
    const auto darkArrow = sample(shaded,frame,.12,0,beltSurfaceY+.006);
    const auto stripe = sample(lit,frame,.006,.32,beltSurfaceY+.002);
    const auto darkStripe = sample(shaded,frame,.006,.32,beltSurfaceY+.002);
    const auto bare = sample(shaded,frame,.1,.32);
    step8Expect(arrow[0] > darkArrow[0]+8 && darkArrow[0] > bare[0]+25,
                "an exposed arrow stays recognizable as it darkens with its belt");
    step8Expect(stripe[0] > darkStripe[0]+8 && darkStripe[0] > bare[0]+4,
                "belt seams retain their own material inside the shadow");
    std::cout << "Arrow and seam red at fixed lamp: " << int(arrow[0]) << " -> " << int(darkArrow[0])
              << ", " << int(stripe[0]) << " -> " << int(darkStripe[0]) << '\n';

    s.pieces.front().startX = s.pieces.front().currentX = 4.0;
    c = beltCamera(4.4);
    Frame end(s,c);
    const auto endLit = render(s,c,lamp,false), endShaded = render(s,c,lamp,true);
    step8Expect(sample(endLit,end,4.74,.24)[0] > sample(endShaded,end,4.74,.24)[0]+6 &&
                sample(endLit,end,4.91,.24) == sample(endShaded,end,4.91,.24),
                "the end shadow reaches the flat surface and leaves the roller clear");
    s.pieces.front().startX = s.pieces.front().currentX = 0;
    c = beltCamera();
    lamp.position = {-4,8,-4};
    const auto sideLit = render(s,c,lamp,false), sideShaded = render(s,c,lamp,true);
    step8Expect(sample(sideLit,frame,.74,.68)[0] > sample(sideShaded,frame,.74,.68)[0]+6 &&
                sample(sideLit,frame,.74,.79) == sample(sideShaded,frame,.74,.79),
                "the shadow reaches the side of the flat belt and does not cover the guard rail");
    lamp.intensity = 0;
    step8Expect(render(s,c,lamp,true) == render(s,c,lamp,false), "turning the point light off removes direct-light shadows");
    lamp.intensity = 1;
    lamp.position[1] = beltSurfaceY;
    step8Expect(render(s,c,lamp,true) == render(s,c,lamp,false), "a lamp on the receiving plane leaves no spurious dark cover");
    lamp.position[1] = beltSurfaceY+1;
    render(s,c,lamp,true);
    lamp.position[1] = 8;
    step8Expect(render(s,c,lamp,true) == sideShaded, "the original shadow returns after placing the lamp at top-vertex height");
}

void testWedgeOrbit() {
    Mesh wedge;
    std::wstring error;
    const bool loaded = loadObj(std::filesystem::u8path(u8"assets/models/楔形.obj"),wedge,error);
    step8Expect(loaded,"load the hand-authored wedge as the shadow caster");
    if (!loaded) return;
    Simulation s;
    s.pieces.clear();
    const auto id = s.addImported(std::move(wedge)).value();
    s.adjustStart(id,-s.findPiece(id)->startX);
    Light lamp{{4,8,0},1};
    Camera c = beltCamera();
    for (int angle : {0,180}) {
        c.azimuthDegrees = angle;
        Frame frame(s,c);
        const auto lit = render(s,c,lamp,false), shaded = render(s,c,lamp,true);
        step8Expect(sample(lit,frame,-.75,0)[0] > sample(shaded,frame,-.75,0)[0]+6 &&
                    sample(lit,frame,1.45,0) == sample(shaded,frame,1.45,0) &&
                    !pick(frame,frame.project(-.75,beltSurfaceY,0),s,c),
                    angle == 0 ? "wedge casts beyond its tall edge and the shadow is not pickable"
                               : "after a half orbit the same belt points stay shaded and illuminated");
    }
}
} // namespace

void testStep8Scene() {
    BitmapContext context;
    const bool ready = context.open();
    step8Expect(ready, "open a Windows bitmap OpenGL context for actual shadow pixel checks");
    if (!ready) return;
    testPausedLights();
    testMarkingsAndEdges();
    testWedgeOrbit();
    step8Expect(glGetError() == GL_NO_ERROR, "rendering and sampling the shadow mask leaves no OpenGL error");
}
