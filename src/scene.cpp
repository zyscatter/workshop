#include "scene.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <GL/gl.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace workshop {
namespace {

constexpr double pi = 3.141592653589793;
constexpr double beltTop = 1.48;
constexpr double boxHeight = 1.00;
constexpr double boxHalfWidth = 0.44;
constexpr double cylinderHeight = 1.14;
constexpr double aimY = 0.95;
constexpr double eyeDistance = 25.0;

using Vec3 = std::array<double, 3>;
struct Camera {
    Vec3 right, up, eye;
};

// eye 从场景中心指向相机。三个单位向量既用于绘制，也用于反算点击射线。
const Camera camera = [] {
    const double az = 26.0 * pi / 180.0, el = 30.0 * pi / 180.0;
    const double sa = std::sin(az), ca = std::cos(az);
    const double se = std::sin(el), ce = std::cos(el);
    return Camera{{ca, 0, -sa}, {-sa * se, ce, -ca * se}, {sa * ce, se, ca * ce}};
}();

struct View { double halfWidth, halfHeight; };

View projectionFor(int width, int height) {
    const double aspect = static_cast<double>(width) / height;
    const double halfHeight = std::max(2.55, 5.95 / aspect);
    return {halfHeight * aspect, halfHeight};
}

struct Color { int r, g, b; };
constexpr Color frame{46, 111, 110}, steel{121, 142, 150}, charcoal{52, 66, 74};
constexpr Color rubber{64, 79, 88}, carton{212, 156, 93}, tape{241, 200, 137};
constexpr Color cylinderBody{76, 139, 183}, cylinderRim{119, 160, 175};
constexpr Color cylinderCap{173, 203, 214}, selectionColor{0, 111, 103};

// 先算好单位圆的 X/Z 偏移。重复首点以闭合侧壁、端盖和选中线。
struct CirclePoint { double x, z; };
const auto cylinderCircle = [] {
    constexpr int sides = 96;
    std::array<CirclePoint, sides + 1> circle{};
    for (int i = 0; i < sides; ++i) {
        const double angle = 2 * pi * i / sides;
        circle[i] = {std::cos(angle), std::sin(angle)};
    }
    circle.back() = circle.front();
    return circle;
}();

void tint(Color c, double light = 1.0) {
    glColor3d(c.r * light / 255.0, c.g * light / 255.0, c.b * light / 255.0);
}

// 轴对齐长方体。同一材料在三个朝向上有不同明度，固定视角下也能分辨各面。
void cuboid(double x0, double y0, double z0, double x1, double y1, double z1, Color color) {
    glBegin(GL_QUADS);
    tint(color);
    glVertex3d(x0,y1,z0); glVertex3d(x0,y1,z1); glVertex3d(x1,y1,z1); glVertex3d(x1,y1,z0);
    tint(color, 0.85);
    glVertex3d(x0,y0,z1); glVertex3d(x1,y0,z1); glVertex3d(x1,y1,z1); glVertex3d(x0,y1,z1);
    glVertex3d(x1,y0,z0); glVertex3d(x0,y0,z0); glVertex3d(x0,y1,z0); glVertex3d(x1,y1,z0);
    tint(color, 0.70);
    glVertex3d(x1,y0,z1); glVertex3d(x1,y0,z0); glVertex3d(x1,y1,z0); glVertex3d(x1,y1,z1);
    glVertex3d(x0,y0,z0); glVertex3d(x0,y0,z1); glVertex3d(x0,y1,z1); glVertex3d(x0,y1,z0);
    glVertex3d(x0,y0,z0); glVertex3d(x1,y0,z0); glVertex3d(x1,y0,z1); glVertex3d(x0,y0,z1);
    glEnd();
}

void flatRect(double x0, double z0, double x1, double z1, double y, Color color) {
    tint(color);
    glBegin(GL_QUADS);
    glVertex3d(x0,y,z0); glVertex3d(x0,y,z1); glVertex3d(x1,y,z1); glVertex3d(x1,y,z0);
    glEnd();
}

void drawFloor() {
    flatRect(-55,-55,55,55,0, {225,231,231});
    tint({209,217,217});
    glBegin(GL_LINES);
    for (int i = -32; i <= 32; ++i) {
        glVertex3d(i,0.002,-32); glVertex3d(i,0.002,32);
        glVertex3d(-32,0.002,i); glVertex3d(32,0.002,i);
    }
    glEnd();
    // 四角的地坪标线和支脚位置共同显示输送机占用的范围。
    for (int x : {-1, 1}) {
        for (int z : {-1, 1}) {
            flatRect(x * 5.48,z * 1.40,x * 4.96,z * 1.35,0.008, {180,157,104});
            flatRect(x * 5.48,z * 1.40,x * 5.43,z * 0.96,0.008, {180,157,104});
        }
    }
    flatRect(-4.87,-0.83,5.09,0.92,0.009, {191,202,200});
}

// 绕 Z 轴的圆柱。明暗随圆周方向变化，正面端盖保持金属色。
void roller(double x, double y, double radius, double halfWidth, Color body, Color cap) {
    constexpr int sides = 32;
    glBegin(GL_QUAD_STRIP);
    for (int i = 0; i <= sides; ++i) {
        const double angle = 2 * pi * i / sides;
        const double dx = std::cos(angle), dy = std::sin(angle);
        tint(body, 0.80 + 0.17 * dy - 0.03 * dx);
        glVertex3d(x + radius*dx,y + radius*dy,-halfWidth);
        glVertex3d(x + radius*dx,y + radius*dy, halfWidth);
    }
    glEnd();
    tint(cap);
    for (int sign : {-1, 1}) {
        glBegin(GL_TRIANGLE_FAN);
        glVertex3d(x,y,sign * halfWidth);
        for (int i = 0; i <= sides; ++i) {
            const double angle = 2 * pi * i / sides;
            glVertex3d(x + radius*std::cos(angle),y + radius*std::sin(angle),sign * halfWidth);
        }
        glEnd();
    }
}

void drawConveyor() {
    for (double x : {-4.15, 0.0, 4.15}) {
        for (double z : {-0.59, 0.59}) {
            cuboid(x-.22,0.013,z-.19,x+.22,.12,z+.19,charcoal);
            cuboid(x-.10,.12,z-.10,x+.10,1.10,z+.10,steel);
        }
        cuboid(x-.08,.32,-.65,x+.08,.43,.65,steel);
    }
    cuboid(-4.21,.32,.54,4.21,.43,.64,steel);
    cuboid(-4.21,.32,-.64,4.21,.43,-.54,steel);
    constexpr double radius = 0.18, end = beltHalfLength - radius;
    for (double x : {-end, end}) {
        roller(x,beltTop-radius,radius,.72,rubber,steel);
        roller(x,beltTop-radius,.083,.823,steel,charcoal);
    }
    cuboid(-end,beltTop-2*radius,-.72,end,beltTop,.72,rubber);
    for (double z : {-.77, .77}) {
        cuboid(-end,1.02,z-.045,end,1.36,z+.045,frame);
        cuboid(-end,1.36,z-.045,end,1.405,z+.045,steel);
    }
    for (int i = -7; i <= 7; ++i) {
        const double x = i * .63;
        flatRect(x,-.69,x+.012,.69,beltTop+.002, {82,97,103});
    }
    // 所有箭头朝世界坐标 +X，与模拟前进方向相同。
    for (double x : {-3.9, -1.95, 0.0, 1.95, 3.9}) {
        tint({150,186,182});
        glBegin(GL_QUAD_STRIP);
        glVertex3d(x-.15,beltTop+.006,-.24); glVertex3d(x-.05,beltTop+.006,-.24);
        glVertex3d(x+.07,beltTop+.006,0);    glVertex3d(x+.17,beltTop+.006,0);
        glVertex3d(x-.15,beltTop+.006,.24);  glVertex3d(x-.05,beltTop+.006,.24);
        glEnd();
    }
}

void drawCarton(double x) {
    glPushMatrix();
    glTranslated(x,beltTop,0);
    cuboid(-boxHalfLength,0,-boxHalfWidth,boxHalfLength,boxHeight,boxHalfWidth,carton);
    flatRect(-.085,-boxHalfWidth,.085,boxHalfWidth,boxHeight+.002,tape);
    const double front = boxHalfWidth+.002;
    cuboid(-.085,.68,front,.085,boxHeight,front+.002,tape);
    // 运单和条码位于朝向相机的长侧面，随纸箱一起移动。
    cuboid(-.42,.26,front,-.09,.55,front+.002, {250,244,220});
    cuboid(-.387,.46,front+.003,-.21,.49,front+.004,charcoal);
    for (int i = 0; i < 8; ++i) {
        const double lineX = -.388 + .034*i;
        const double lineWidth = (i % 3 == 0) ? .020 : .011;
        cuboid(lineX,.30,front+.003,lineX+lineWidth,.396,front+.004,charcoal);
    }
    glPopMatrix();
}

void drawCylinderBand(double y0, double y1, Color color) {
    glBegin(GL_QUAD_STRIP);
    for (const CirclePoint& p : cylinderCircle) {
        tint(color, 0.81 + 0.18 * (0.8 * p.z - 0.6 * p.x));
        glVertex3d(cylinderRadius * p.x, y0, cylinderRadius * p.z);
        glVertex3d(cylinderRadius * p.x, y1, cylinderRadius * p.z);
    }
    glEnd();
}

void drawCylinder(double x) {
    glPushMatrix();
    glTranslated(x, beltTop, 0);
    constexpr double rimHeight = 0.055;
    drawCylinderBand(0, rimHeight, cylinderRim);
    drawCylinderBand(rimHeight, cylinderHeight - rimHeight, cylinderBody);
    drawCylinderBand(cylinderHeight - rimHeight, cylinderHeight, cylinderRim);
    tint(cylinderCap);
    glBegin(GL_TRIANGLE_FAN);
    glVertex3d(0, cylinderHeight, 0);
    for (const CirclePoint& p : cylinderCircle) {
        glVertex3d(cylinderRadius * p.x, cylinderHeight, cylinderRadius * p.z);
    }
    glEnd();
    glPopMatrix();
}

void drawCartonSelection(double x) {
    constexpr double gap = 0.018;
    const double x0 = x-boxHalfLength-gap, x1 = x+boxHalfLength+gap;
    const double y0 = beltTop+.010, y1 = beltTop+boxHeight+gap;
    const double z1 = boxHalfWidth+gap;
    for (double y : {y0, y1}) {
        glBegin(GL_LINE_LOOP);
        glVertex3d(x0,y,-z1); glVertex3d(x1,y,-z1); glVertex3d(x1,y,z1); glVertex3d(x0,y,z1);
        glEnd();
    }
    glBegin(GL_LINES);
    for (double edgeX : {x0, x1}) {
        for (double z : {-z1, z1}) {
            glVertex3d(edgeX,y0,z); glVertex3d(edgeX,y1,z);
        }
    }
    glEnd();
}

void drawCylinderSelection(double x) {
    constexpr double gap = 0.012;
    const double radius = cylinderRadius + gap;
    const double bottom = beltTop + gap, top = beltTop + cylinderHeight + gap;
    for (double y : {bottom, top}) {
        glBegin(GL_LINE_STRIP);
        for (const CirclePoint& p : cylinderCircle) {
            glVertex3d(x + radius * p.x, y, radius * p.z);
        }
        glEnd();
    }
    // 与视线相切的两条母线就是当前视角下圆柱的左右轮廓。
    glBegin(GL_LINES);
    for (int side : {-1, 1}) {
        const double edgeX = x + side * radius * camera.right[0];
        const double edgeZ = side * radius * camera.right[2];
        glVertex3d(edgeX, bottom, edgeZ);
        glVertex3d(edgeX, top, edgeZ);
    }
    glEnd();
}

constexpr double miss = std::numeric_limits<double>::infinity();

double cartonHitDistance(const Vec3& origin, double x) {
    const Vec3 low{x - boxHalfLength, beltTop, -boxHalfWidth};
    const Vec3 high{x + boxHalfLength, beltTop + boxHeight, boxHalfWidth};
    double entry = 0, exit = miss;
    // 固定相机的三个 eye 分量为正，射线沿 -eye 前进。
    for (int axis = 0; axis < 3; ++axis) {
        entry = std::max(entry, (origin[axis] - high[axis]) / camera.eye[axis]);
        exit = std::min(exit, (origin[axis] - low[axis]) / camera.eye[axis]);
    }
    return entry <= exit ? entry : miss;
}

double cylinderHitDistance(const Vec3& origin, double x) {
    const double ox = origin[0] - x, oz = origin[2];
    const double ex = camera.eye[0], ez = camera.eye[2];
    // 水平截面圆内的区间由 (ox - t*ex)^2 + (oz - t*ez)^2 <= r^2 得到。
    const double a = ex * ex + ez * ez;
    const double b = ox * ex + oz * ez;
    const double c = ox * ox + oz * oz - cylinderRadius * cylinderRadius;
    const double discriminant = b * b - a * c;
    if (discriminant < 0) return miss;
    const double root = std::sqrt(discriminant);
    const double enterSide = (b - root) / a, leaveSide = (b + root) / a;
    // 与上下端盖之间的高度区间取交；首个交点可能落在侧壁，也可能落在顶面。
    const double enterTop = (origin[1] - beltTop - cylinderHeight) / camera.eye[1];
    const double leaveBottom = (origin[1] - beltTop) / camera.eye[1];
    const double entry = std::max({0.0, enterSide, enterTop});
    return entry <= std::min(leaveSide, leaveBottom) ? entry : miss;
}

}  // namespace

void drawScene(int width, int height, const Simulation& simulation, std::optional<PieceId> selected) {
    if (width <= 0 || height <= 0) return;
    glViewport(0,0,width,height);
    glClearColor(.882f,.906f,.906f,1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);  // 表面等深时，保留先绘制的工件。
    const View view = projectionFor(width,height);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(-view.halfWidth,view.halfWidth,-view.halfHeight,view.halfHeight,1,80);
    glMatrixMode(GL_MODELVIEW);
    // 矩阵以列优先排列；每个世界坐标投影到相机的右、上、朝眼睛三个方向。
    const double rotation[] = {
        camera.right[0],camera.up[0],camera.eye[0],0,
        camera.right[1],camera.up[1],camera.eye[1],0,
        camera.right[2],camera.up[2],camera.eye[2],0,
        0,0,0,1
    };
    glLoadIdentity();
    glTranslated(0,0,-eyeDistance);
    glMultMatrixd(rotation);
    glTranslated(0,-aimY,0);
    drawFloor();
    drawConveyor();
    for (const Workpiece& piece : simulation.pieces) {
        if (piece.shape == Shape::Carton) drawCarton(piece.currentX);
        else drawCylinder(piece.currentX);
    }
    const Workpiece* active = selected ? simulation.findPiece(*selected) : nullptr;
    if (active) {
        tint(selectionColor);
        glLineWidth(3);
        if (active->shape == Shape::Carton) drawCartonSelection(active->currentX);
        else drawCylinderSelection(active->currentX);
        glLineWidth(1);
    }
}

std::optional<PieceId> pickWorkpiece(int width, int height, int mouseX, int mouseY,
                                     const Simulation& simulation) {
    if (mouseX < 0 || mouseX >= width || mouseY < 0 || mouseY >= height) return std::nullopt;
    const View view = projectionFor(width,height);
    const double horizontal = (2 * (mouseX+.5) / width - 1) * view.halfWidth;
    const double vertical = (1 - 2 * (mouseY+.5) / height) * view.halfHeight;
    Vec3 origin{0, aimY, 0};
    for (int axis = 0; axis < 3; ++axis) {
        origin[axis] += horizontal * camera.right[axis] + vertical * camera.up[axis]
                      + eyeDistance * camera.eye[axis];
    }
    std::optional<PieceId> closest;
    double nearest = miss;
    for (const Workpiece& piece : simulation.pieces) {
        const double distance = piece.shape == Shape::Carton
            ? cartonHitDistance(origin, piece.currentX) : cylinderHitDistance(origin, piece.currentX);
        // 与绘制时的 GL_LESS 相同：两个工件完全重合时保留先遇到的编号。
        if (distance < nearest) {
            closest = piece.id;
            nearest = distance;
        }
    }
    return closest;
}

}  // namespace workshop
