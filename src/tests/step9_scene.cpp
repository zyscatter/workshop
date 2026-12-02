#include "render_fixture.h"
#include "step9_check.h"
#include "../architecture.h"
#include "../shadow.h"

#include <algorithm>
#include <iostream>
#include <vector>

namespace {
using namespace workshop;
using namespace workshop::test;

Camera aisleCamera(double azimuth = 180.0) {
    Camera camera;
    camera.azimuthDegrees = azimuth;
    camera.elevationDegrees = 8.0;
    camera.target = {0,1.8,0};
    return camera;
}

std::optional<PieceId> hitAt(const Pixel& pixel, const Simulation& simulation, const Camera& camera,
                             const WorkshopWall* wall) {
    return pickWorkpiece(width,height,int(std::floor(pixel.x)),int(std::floor(pixel.y)),simulation,camera,wall);
}

std::array<GLubyte,4> colorAt(const Pixel& pixel) {
    std::array<GLubyte,4> rgba{};
    glReadPixels(int(pixel.x),height-1-int(pixel.y),1,1,GL_RGBA,GL_UNSIGNED_BYTE,rgba.data());
    return rgba;
}

int outlinePixels() {
    std::vector<std::array<GLubyte,4>> image(width*height);
    glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,image.data());
    return static_cast<int>(std::count_if(image.begin(),image.end(),[](const auto& pixel) {
        return pixel[0] < 8 && pixel[1] > 100 && pixel[2] > 90;
    }));
}

void testWindowToDoor() {
    WorkshopWall wall;
    Simulation s;
    s.pieces = {{3,Shape::HexFrustum,-3.75}};
    const Camera camera = aisleCamera();
    s.toggleRun();
    s.advance(1.75);
    const Frame window(s,camera,width,height,3,&wall);
    const Pixel throughWindow = window.project(-2,2,0);
    const auto windowColor = colorAt(throughWindow);
    const int windowOutline = outlinePixels();
    drawScene(width,height,s,3,camera);
    step9Expect(hitAt(throughWindow,s,camera,&wall) == 3 && windowColor == colorAt(throughWindow)
                && windowOutline > 30, "the running frustum is visible, outlined and selectable through the window");

    s.advance(2.20);
    const Frame pier(s,camera,width,height,3,&wall);
    const Pixel behindPier = pier.project(s.pieces[0].currentX,2,0);
    step9Expect(!hitAt(behindPier,s,camera,&wall) && hitAt(behindPier,s,camera,nullptr) == 3
                && outlinePixels() == 0, "the solid pier blocks both picking and the selected frustum outline");

    s.advance(1.80);
    s.toggleRun();
    const Frame closed(s,camera,width,height,3,&wall);
    const Pixel behindDoor = closed.project(2,2,0);
    const Pixel jamb = closed.project(2.91,2.0,wall.position[2]);
    const auto closedColor = colorAt(behindDoor), jambColor = colorAt(jamb);
    const int closedOutline = outlinePixels();
    step9Expect(!hitAt(behindDoor,s,camera,&wall) && closedOutline == 0,
                "the closed door also masks every selected edge");
    wall.door = DoorState::Open;
    drawScene(width,height,s,3,camera,{},true,&wall);
    const int openOutline = outlinePixels();
    step9Expect(s.mode == Mode::Paused && hitAt(behindDoor,s,camera,&wall) == 3
                && colorAt(behindDoor) != closedColor && colorAt(jamb) == jambColor && openOutline > 30,
                "opening the paused door reveals the same piece and keeps the stationary jamb pixel");
    std::cout << "Selected outline pixels through window / behind closed door / through open door: "
              << windowOutline << " / " << closedOutline << " / " << openOutline << '\n';
}

void testObliqueAndInteriorViews() {
    WorkshopWall wall;
    wall.door = DoorState::Open;
    Simulation s;
    s.pieces = {{3,Shape::HexFrustum,2}};
    Camera camera = aisleCamera(200);
    const Frame leaf(s,camera,width,height,{},&wall);
    const Pixel behindLeaf = leaf.project(2,2,0);
    step9Expect(hitAt(behindLeaf,s,camera,nullptr) == 3 && !hitAt(behindLeaf,s,camera,&wall),
                "from the hinge side the opened leaf itself blocks a ray through the doorway");
    camera = aisleCamera(160);
    const Frame doorway(s,camera,width,height,{},&wall);
    step9Expect(hitAt(doorway.project(2,2,0),s,camera,&wall) == 3,
                "from the opposite angle the doorway is clear");

    wall.door = DoorState::Closed;
    camera = aisleCamera(0);
    const Frame inside(s,camera,width,height,{},&wall);
    const Pixel inFront = inside.project(2,2,0);
    const auto interiorColor = colorAt(inFront);
    drawScene(width,height,s,{},camera);
    step9Expect(hitAt(inFront,s,camera,&wall) == 3 && interiorColor == colorAt(inFront),
                "from inside, the workpiece in front of the closed door stays visible and selectable");

    // 斜射线从窗洞进入，在窗左立框朝洞内的窄面上取样；背后另摆一件可拾取的工件。
    camera = aisleCamera(150);
    s.pieces = {{3,Shape::HexFrustum,-4.27}};
    const Frame reveal(s,camera,width,height,{},&wall);
    const Pixel edge = reveal.project(-3.32,2.16,wall.position[2]);
    GLfloat depth = 1;
    glReadPixels(int(edge.x),height-1-int(edge.y),1,1,GL_DEPTH_COMPONENT,GL_FLOAT,&depth);
    step9Expect(hitAt(edge,s,camera,nullptr) == 3 && !hitAt(edge,s,camera,&wall)
                && std::abs(2*depth - 1 - edge.depth) < .00025,
                "oblique depth and click both land on the inner side of the thick window frame");
}

void testResumedShadow() {
    WorkshopWall wall;
    Simulation s;
    s.pieces = {{3,Shape::HexFrustum,-3.75}};
    s.toggleRun();
    s.advance(5.75);
    s.toggleRun();
    wall.door = DoorState::Open;
    Camera camera = aisleCamera(150);
    camera.elevationDegrees = 62;
    camera.target = {2.5,beltSurfaceY,0};
    const Frame frame(s,camera,width,height,{},&wall);
    // 固定相机、灯和建筑，在裸露带面上沿 X 每隔 .025 取一点。每一帧单独
    // 对照关阴影/开阴影的同一像素，避免把带面接缝、墙或工件的颜色算作阴影。
    const auto eastShadowEdge = [&] {
        constexpr int samples = 129;
        std::array<int,samples> lit{};
        const auto probe = [&](int i) { return frame.project(1.5 + .025*i,beltSurfaceY,-.45); };
        drawScene(width,height,s,{},camera,{},false,&wall);
        for (int i = 0; i < samples; ++i) lit[i] = colorAt(probe(i))[0];
        drawScene(width,height,s,{},camera,{},true,&wall);
        double rightmost = 0;
        for (int i = 0; i < samples; ++i) {
            if (lit[i] - colorAt(probe(i))[0] > 6) rightmost = 1.5 + .025*i;
        }
        return rightmost;
    };
    const double pausedEdge = eastShadowEdge();
    s.toggleRun();
    s.advance(.5);
    const double resumedEdge = eastShadowEdge();
    step9Expect(s.mode == Mode::Running && s.pieces.front().currentX == 2.5 &&
                pausedEdge > 2.5 && resumedEdge - pausedEdge > .4 && resumedEdge - pausedEdge < .8,
                "in the oblique open-door scene the bare-belt shadow follows the resumed frustum");
    std::cout << "Belt shadow east edge at Z=-0.45 for X=2 -> 2.5: " << pausedEdge
              << " -> " << resumedEdge << '\n';
}

void testArchitectureFraming() {
    Simulation s;
    WorkshopWall wall;
    wall.door = DoorState::Open;
    Camera camera = aisleCamera(91);
    camera.elevationDegrees = 22;
    constexpr int w = 320, h = 600;
    camera.fit(s,w,h,&wall);
    const Frame frame(s,camera,w,h,{},&wall);
    bool fits = true;
    for (const auto& part : wallParts(wall))
        for (const double x : {part.low[0],part.high[0]})
            for (const double y : {part.low[1],part.high[1]})
                for (const double z : {part.low[2],part.high[2]}) {
                    const Pixel p = frame.project(x,y,z);
                    fits = fits && p.x > .04*w && p.x < .96*w && p.y > .04*h && p.y < .96*h
                                && std::abs(p.depth) < 1;
                }
    step9Expect(fits, "F leaves a margin around all wall and open-door corners in a narrow viewport");

    wall.position[2] = -150;
    for (double azimuth : {0.0,180.0}) {
        camera = aisleCamera(azimuth);
        camera.fit(s,w,h,&wall);
        const Frame distant(s,camera,w,h,{},&wall);
        const Pixel point = distant.project(0,2,wall.position[2]);
        step9Expect(std::abs(point.depth) < 1 && std::abs(distant.project(0,2,0).depth) < 1,
                    "the depth interval covers distant architecture and equipment on either side");
    }
}
} // namespace

void testStep9Scene() {
    workshop::test::BitmapContext context;
    const bool ready = context.open();
    step9Expect(ready,"open the in-memory OpenGL viewport for architectural rendering");
    if (!ready) return;
    testWindowToDoor();
    testObliqueAndInteriorViews();
    testResumedShadow();
    testArchitectureFraming();
    step9Expect(glGetError() == GL_NO_ERROR,"drawing walls and apertures leaves the OpenGL state valid");
}
