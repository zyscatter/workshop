#include "scene.h"
#include "architecture.h"
#include "shadow.h"
#include "texture.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <GL/gl.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>

namespace workshop {
namespace {

constexpr double pi = 3.141592653589793;
constexpr double beltTop = beltSurfaceY;
constexpr double beltArrowY = beltTop + .006;
constexpr double axleHalfWidth = .823;
constexpr double boxHeight = 1.00;
constexpr double cylinderHeight = 1.14;
// 正交相机的深度原点固定在场景前方，足够容纳整块 110 × 110 的地面。
constexpr double eyeDistance = 85.0;

using Vec3 = std::array<double, 3>;
struct Basis {
    Vec3 right, up, eye;
};

// eye 从观察目标指向相机。三个正交单位向量供绘制、平移、取景和拾取共用。
Basis basisFor(const Camera& camera) {
    const double az = camera.azimuthDegrees * pi / 180.0;
    const double el = camera.elevationDegrees * pi / 180.0;
    const double sa = std::sin(az), ca = std::cos(az);
    const double se = std::sin(el), ce = std::cos(el);
    return {{ca, 0, -sa}, {-sa * se, ce, -ca * se}, {sa * ce, se, ca * ce}};
}

double dot(const Vec3& a, const Vec3& b) {
    return a[0]*b[0] + a[1]*b[1] + a[2]*b[2];
}

Vec3 difference(const Vec3& a, const Vec3& b) {
    return {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
}

Vec3 crossProduct(const Vec3& a, const Vec3& b) {
    return {a[1]*b[2] - a[2]*b[1], a[2]*b[0] - a[0]*b[2], a[0]*b[1] - a[1]*b[0]};
}

Vec3 unitNormal(const Vec3& a, const Vec3& b, const Vec3& c) {
    Vec3 n = crossProduct(difference(b, a), difference(c, a));
    const double length = std::hypot(n[0], n[1], n[2]);
    if (length > 0) for (double& component : n) component /= length;
    return n;
}

struct View { double halfWidth, halfHeight; };

View projectionFor(int width, int height, double magnification) {
    const double aspect = static_cast<double>(width) / height;
    const double halfHeight = std::max(2.55, 5.95 / aspect) / magnification;
    return {halfHeight * aspect, halfHeight};
}

struct Range { double low, high; };

std::optional<WallParts> sceneWallParts(const WorkshopWall* wall) {
    if (wall) return wallParts(*wall);
    return std::nullopt;
}

// 沿屏幕或深度轴计算设备、工件与当前门窗实体的范围。地面不参与取景。
Range projectedRange(const Simulation& simulation, const Vec3& axis, const std::optional<WallParts>& parts) {
    constexpr double equipmentMidY = beltArrowY / 2.0;
    const double equipmentCenter = equipmentMidY * axis[1];
    // 包住两端滚筒、转轴和支脚的设备边界。
    const double equipmentRadius = beltHalfLength * std::abs(axis[0]) +
                                   equipmentMidY * std::abs(axis[1]) + axleHalfWidth * std::abs(axis[2]);
    Range range{equipmentCenter - equipmentRadius, equipmentCenter + equipmentRadius};
    for (const Workpiece& piece : simulation.pieces) {
        const auto rotation = yRotation(piece.angleDegrees);
        const double localX = axis[0] * rotation.cosine - axis[2] * rotation.sine;
        const double localZ = axis[0] * rotation.sine + axis[2] * rotation.cosine;
        const double base = piece.currentX * axis[0] + beltTop * axis[1];
        if (piece.shape == Shape::Cylinder) {
            const double center = base + cylinderHeight / 2 * axis[1];
            const double radius = cylinderRadius * std::hypot(piece.lengthScale * localX, localZ)
                                + cylinderHeight / 2 * std::abs(axis[1]);
            range.low = std::min(range.low, center - radius);
            range.high = std::max(range.high, center + radius);
        } else {
            for (const Vec3& v : piece.geometry().vertices) {
                const double position = base + localX * piece.lengthScale * v[0]
                                      + axis[1] * v[1] + localZ * v[2];
                range.low = std::min(range.low, position);
                range.high = std::max(range.high, position);
            }
        }
    }
    if (parts) {
        for (const WallPart& part : *parts) {
            // 线性投影在盒子上沿各轴独立取最小/最大值，包含打开后伸向走道的门扇。
            double low = 0, high = 0;
            for (int i = 0; i < 3; ++i) {
                const double a = part.low[i] * axis[i], b = part.high[i] * axis[i];
                low += std::min(a,b);
                high += std::max(a,b);
            }
            range.low = std::min(range.low,low);
            range.high = std::max(range.high,high);
        }
    }
    return range;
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

void tint(Color c) {
    glColor3ub(static_cast<GLubyte>(c.r), static_cast<GLubyte>(c.g), static_cast<GLubyte>(c.b));
}

// 当前模型视图只有相机变换，此刻提交的灯固定在世界中。正交投影的视线彼此平行。
void configureLight(const Light& light) {
    const GLfloat strength = static_cast<GLfloat>(light.intensity);
    const GLfloat position[]{static_cast<GLfloat>(light.position[0]), static_cast<GLfloat>(light.position[1]),
                             static_cast<GLfloat>(light.position[2]), 1};
    const GLfloat ambient[]{.62f, .62f, .62f, 1};
    const GLfloat diffuse[]{.56f * strength, .56f * strength, .56f * strength, 1};
    const GLfloat specular[]{strength, strength, strength, 1};
    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, ambient);
    glLightModeli(GL_LIGHT_MODEL_LOCAL_VIEWER, GL_FALSE);
    glLightfv(GL_LIGHT0, GL_POSITION, position);
    glLightfv(GL_LIGHT0, GL_DIFFUSE, diffuse);
    glLightfv(GL_LIGHT0, GL_SPECULAR, specular);
    glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
    glEnable(GL_COLOR_MATERIAL);
    glEnable(GL_LIGHT0);
    glEnable(GL_LIGHTING);
    // 圆柱和球提交平滑顶点法线，归一化后参与点光源计算。
    glEnable(GL_NORMALIZE);
}

void applyFinish(Finish finish) {
    const GLfloat strength = finish == Finish::Glossy ? .95f : 0.f;
    const GLfloat specular[]{strength, strength, strength, 1};
    glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, specular);
    glMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, 18.f);
}

// 轴对齐长方体，每个面给出朝外的单位法线。
void cuboid(double x0, double y0, double z0, double x1, double y1, double z1, Color color) {
    tint(color);
    glBegin(GL_QUADS);
    glNormal3d(0,1,0);
    glVertex3d(x0,y1,z0); glVertex3d(x0,y1,z1); glVertex3d(x1,y1,z1); glVertex3d(x1,y1,z0);
    glNormal3d(0,0,1);
    glVertex3d(x0,y0,z1); glVertex3d(x1,y0,z1); glVertex3d(x1,y1,z1); glVertex3d(x0,y1,z1);
    glNormal3d(0,0,-1);
    glVertex3d(x1,y0,z0); glVertex3d(x0,y0,z0); glVertex3d(x0,y1,z0); glVertex3d(x1,y1,z0);
    glNormal3d(1,0,0);
    glVertex3d(x1,y0,z1); glVertex3d(x1,y0,z0); glVertex3d(x1,y1,z0); glVertex3d(x1,y1,z1);
    glNormal3d(-1,0,0);
    glVertex3d(x0,y0,z0); glVertex3d(x0,y0,z1); glVertex3d(x0,y1,z1); glVertex3d(x0,y1,z0);
    glNormal3d(0,-1,0);
    glVertex3d(x0,y0,z0); glVertex3d(x1,y0,z0); glVertex3d(x1,y0,z1); glVertex3d(x0,y0,z1);
    glEnd();
}

void drawWorkshopWall(const WallParts& parts) {
    for (const WallPart& part : parts) {
        Color color{};
        switch (part.material) {
            case WallMaterial::Plaster: color = {219,213,195}; break;
            case WallMaterial::Frame:   color = {58,79,82}; break;
            case WallMaterial::Door:    color = {56,111,116}; break;
            case WallMaterial::Panel:   color = {87,144,144}; break;
            case WallMaterial::Metal:   color = {192,153,85}; break;
        }
        cuboid(part.low[0],part.low[1],part.low[2],part.high[0],part.high[1],part.high[2],color);
    }
}

void flatRect(double x0, double z0, double x1, double z1, double y, Color color) {
    tint(color);
    glBegin(GL_QUADS);
    glNormal3d(0,1,0);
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
    tint(body);
    glBegin(GL_QUAD_STRIP);
    for (int i = 0; i <= sides; ++i) {
        const double angle = 2 * pi * i / sides;
        const double dx = std::cos(angle), dy = std::sin(angle);
        glNormal3d(dx, dy, 0);
        glVertex3d(x + radius*dx,y + radius*dy,-halfWidth);
        glVertex3d(x + radius*dx,y + radius*dy, halfWidth);
    }
    glEnd();
    tint(cap);
    for (int sign : {-1, 1}) {
        glNormal3d(0, 0, sign);
        glBegin(GL_TRIANGLE_FAN);
        glVertex3d(x,y,sign * halfWidth);
        for (int i = 0; i <= sides; ++i) {
            const double angle = 2 * pi * i / sides;
            glVertex3d(x + radius*std::cos(angle),y + radius*std::sin(angle),sign * halfWidth);
        }
        glEnd();
    }
}

void drawBeltMarkings() {
    for (int i = -7; i <= 7; ++i) {
        const double x = i * .63;
        flatRect(x,-.69,x+.012,.69,beltTop+.002, {82,97,103});
    }
    tint({150,186,182});
    glNormal3d(0,1,0);
    for (double x : {-3.9, -1.95, 0.0, 1.95, 3.9}) {
        glBegin(GL_QUAD_STRIP);
        glVertex3d(x-.15,beltArrowY,-.24); glVertex3d(x-.05,beltArrowY,-.24);
        glVertex3d(x+.07,beltArrowY,0);    glVertex3d(x+.17,beltArrowY,0);
        glVertex3d(x-.15,beltArrowY,.24);  glVertex3d(x-.05,beltArrowY,.24);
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
    constexpr double end = beltSurfaceHalfX, radius = beltHalfLength - end;
    for (double x : {-end, end}) {
        roller(x,beltTop-radius,radius,.72,rubber,steel);
        roller(x,beltTop-radius,.083,axleHalfWidth,steel,charcoal);
    }
    cuboid(-end,beltTop-2*radius,-beltSurfaceHalfZ,end,beltTop,beltSurfaceHalfZ,rubber);
    for (double z : {-.77, .77}) {
        cuboid(-end,1.02,z-.045,end,1.36,z+.045,frame);
        cuboid(-end,1.36,z-.045,end,1.405,z+.045,steel);
    }
    drawBeltMarkings();
}

// 投影均为已裁切的凸多边形。一行穿过凸多边形只得到一个区间，重复覆盖仍是 255。
void fillShadowMask(const ShadowPolygon& polygon, int width, int height, std::vector<GLubyte>& mask) {
    if (polygon.size() < 3) return;
    const auto toRow = [height](double z) {
        return std::clamp(static_cast<int>(std::ceil((z / (2*beltSurfaceHalfZ) + .5)*height - .5)),
                          0, height);
    };
    const auto toColumn = [width](double x) {
        return std::clamp(static_cast<int>(std::ceil((x / (2*beltSurfaceHalfX) + .5)*width - .5)),
                          0, width);
    };
    const auto zBounds = std::minmax_element(polygon.begin(), polygon.end(),
        [](const ShadowPoint& a, const ShadowPoint& b) { return a[1] < b[1]; });
    const int lastRow = toRow((*zBounds.second)[1]);
    for (int row = toRow((*zBounds.first)[1]); row < lastRow; ++row) {
        const double z = ((row + .5) / height - .5) * 2*beltSurfaceHalfZ;
        double left = beltSurfaceHalfX, right = -beltSurfaceHalfX;
        ShadowPoint previous = polygon.back();
        for (const auto& next : polygon) {
            if ((previous[1] > z) != (next[1] > z)) {
                const double t = (z - previous[1]) / (next[1] - previous[1]);
                const double x = previous[0] + t * (next[0] - previous[0]);
                left = std::min(left, x);
                right = std::max(right, x);
            }
            previous = next;
        }
        if (left < right) {
            const auto start = mask.begin() + row*width;
            std::fill(start + toColumn(left), start + toColumn(right), GLubyte{255});
        }
    }
}

void drawBeltShadows(const Simulation& simulation, const Light& light) {
    const auto polygons = beltShadowPolygons(simulation, light);
    if (polygons.empty()) return;
    GLint maximum = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maximum);
    const int width = std::min(1024, maximum), height = std::min(256, maximum);
    if (width <= 0 || height <= 0) return;
    std::vector<GLubyte> mask(width * height, 0);
    for (const auto& polygon : polygons) fillShadowMask(polygon, width, height, mask);

    glPushAttrib(GL_TEXTURE_BIT | GL_ENABLE_BIT | GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    // 1、2 是逐件的条纹和棋盘；3 专用于当前上下文的带面覆盖图。
    constexpr GLuint shadowTexture = 3;
    const bool allocated = glIsTexture(shadowTexture) == GL_TRUE;
    glBindTexture(GL_TEXTURE_2D, shadowTexture);
    glPushClientAttrib(GL_CLIENT_PIXEL_STORE_BIT);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
    if (allocated) {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, height, GL_ALPHA, GL_UNSIGNED_BYTE, mask.data());
    } else {
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_ALPHA, width, height, 0, GL_ALPHA, GL_UNSIGNED_BYTE, mask.data());
    }
    glPopClientAttrib();
    const GLdouble s[]{1/(2*beltSurfaceHalfX), 0, 0, .5};
    const GLdouble t[]{0, 0, 1/(2*beltSurfaceHalfZ), .5};
    glTexGeni(GL_S, GL_TEXTURE_GEN_MODE, GL_OBJECT_LINEAR);
    glTexGeni(GL_T, GL_TEXTURE_GEN_MODE, GL_OBJECT_LINEAR);
    glTexGendv(GL_S, GL_OBJECT_PLANE, s);
    glTexGendv(GL_T, GL_OBJECT_PLANE, t);
    glEnable(GL_TEXTURE_GEN_S);
    glEnable(GL_TEXTURE_GEN_T);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glEnable(GL_ALPHA_TEST);
    glAlphaFunc(GL_GREATER, .5f);
    // 只有遮住的带面与标记重画一次。关闭点光源，保留环境光与各自的底色。
    glDisable(GL_LIGHT0);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_FALSE);
    flatRect(-beltSurfaceHalfX,-beltSurfaceHalfZ,beltSurfaceHalfX,beltSurfaceHalfZ,beltTop,rubber);
    drawBeltMarkings();
    glPopAttrib();
}

void drawCartonLabel() {
    flatRect(-.085,-boxHalfWidth,.085,boxHalfWidth,boxHeight+.002,tape);
    const double front = boxHalfWidth+.002;
    cuboid(-.085,.68,front,.085,boxHeight,front+.002,tape);
    // 运单和条码固定在本地 +Z 长侧面，绕到箱背后会由深度测试遮住。
    cuboid(-.42,.26,front,-.09,.55,front+.002, {250,244,220});
    cuboid(-.387,.46,front+.003,-.21,.49,front+.004,charcoal);
    for (int i = 0; i < 8; ++i) {
        const double lineX = -.388 + .034*i;
        const double lineWidth = (i % 3 == 0) ? .020 : .011;
        cuboid(lineX,.30,front+.003,lineX+lineWidth,.396,front+.004,charcoal);
    }
}

Color meshColor(Shape shape) {
    switch (shape) {
        case Shape::Carton:   return carton;
        case Shape::Cylinder: return cylinderBody;
        case Shape::Cube:     return {202, 164, 111};
        case Shape::Sphere:   return {113, 155, 136};
        case Shape::Cone:     return {201, 123, 93};
        case Shape::HexPrism: return {101, 148, 173};
        default:              return {197, 149, 106};
    }
}

// 一份局部网格供绘制、贴图、拾取及导出共用。相机和模型变换均不改变纹理坐标。
void drawMesh(const Workpiece& piece) {
    const Mesh& mesh = piece.geometry();
    const auto rotation = yRotation(piece.angleDegrees);
    const auto rgb = baseColor(piece);
    const Color color{rgb[0], rgb[1], rgb[2]};
    const bool textured = bindPattern(piece.appearance.pattern);
    applyFinish(piece.appearance.finish);
    glBegin(GL_TRIANGLES);
    for (const auto& face : mesh.triangles) {
        const Vec3& a = mesh.vertices[face[0]];
        const Vec3& b = mesh.vertices[face[1]];
        const Vec3& c = mesh.vertices[face[2]];
        // 对内建工件与已烘焙 OBJ 使用相同的顶点和法线计算路径。
        const std::array<Vec3,3> corners{
            transformMeshVertex(a, piece.lengthScale, rotation),
            transformMeshVertex(b, piece.lengthScale, rotation),
            transformMeshVertex(c, piece.lengthScale, rotation)};
        const Vec3 normal = unitNormal(corners[0], corners[1], corners[2]);
        const Vec3 localNormal = textured ? unitNormal(a, b, c) : Vec3{};
        const bool cylinder = piece.shape == Shape::Cylinder;
        const bool cap = cylinder && a[1] == b[1] && b[1] == c[1];
        Color faceColor = color;
        if (cylinder && !piece.appearance.color) {
            const double y = (a[1] + b[1] + c[1]) / 3;
            if (cap) faceColor = cylinderCap;
            else if (y < .055 || y > cylinderHeight - .055) faceColor = cylinderRim;
        }
        tint(faceColor);
        glNormal3dv(normal.data());
        for (std::size_t i = 0; i < face.size(); ++i) {
            const Vec3& v = mesh.vertices[face[i]];
            if ((cylinder && !cap) || piece.shape == Shape::Sphere) {
                // 平滑法线使用 R * S 的逆转置，即先逆缩放 X，再旋转。
                const double ny = cylinder ? 0 : v[1] - .5;
                const Vec3 smooth = transformMeshVertex({v[0], ny, v[2]}, 1 / piece.lengthScale, rotation);
                glNormal3dv(smooth.data());
            }
            if (textured) {
                const auto uv = textureCoordinates(v, localNormal, piece.appearance.repeats);
                glTexCoord2dv(uv.data());
            }
            glVertex3dv(corners[i].data());
        }
    }
    glEnd();
    glDisable(GL_TEXTURE_2D);
}

void drawCartonSelection() {
    constexpr double gap = 0.018;
    const double x0 = -boxHalfLength-gap, x1 = boxHalfLength+gap;
    const double y0 = .010, y1 = boxHeight+gap;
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

// OpenGL 的模型矩阵为 T * R * S，顶点先沿自身 X 缩放，再绕竖轴转动。
void applyPieceTransform(const Workpiece& piece) {
    glTranslated(piece.currentX, beltTop, 0);
    glRotated(piece.angleDegrees, 0, 1, 0);
    glScaled(piece.lengthScale, 1, 1);
}

// 将世界向量逆旋转并逆缩放。向量没有平移项。
Vec3 toLocalVector(const Vec3& world, const Workpiece& piece) {
    const YRotation r = yRotation(piece.angleDegrees);
    return {(r.cosine * world[0] - r.sine * world[2]) / piece.lengthScale,
            world[1], r.sine * world[0] + r.cosine * world[2]};
}

void drawCylinderSelection(const Workpiece& piece, const Vec3& eye) {
    constexpr double gap = 0.012;
    const double radius = cylinderRadius + gap;
    const double bottom = gap, top = cylinderHeight + gap;
    for (double y : {bottom, top}) {
        glBegin(GL_LINE_STRIP);
        for (const CirclePoint& p : cylinderCircle) {
            glVertex3d(radius * p.x, y, radius * p.z);
        }
        glEnd();
    }
    // 在原始圆里，切点半径正交于局部视线。变换后这两条母线仍与椭圆相切。
    const Vec3 localEye = toLocalVector(eye, piece);
    const double horizontal = std::hypot(localEye[0], localEye[2]);
    glBegin(GL_LINES);
    for (int side : {-1, 1}) {
        const double edgeX = side * radius * localEye[2] / horizontal;
        const double edgeZ = -side * radius * localEye[0] / horizontal;
        glVertex3d(edgeX, bottom, edgeZ);
        glVertex3d(edgeX, top, edgeZ);
    }
    glEnd();
}

struct OutlineEdge {
    std::array<std::size_t, 2> ends{};
    Vec3 first{}, second{};
    int faces = 0;
};

// 邻接关系由不变的局部网格决定。相机或工件运动时只重判轮廓方向。
const std::vector<OutlineEdge>& outlineEdges(const Workpiece& piece) {
    static const Mesh* previous = nullptr;
    static std::weak_ptr<const Mesh> imported;
    static std::vector<OutlineEdge> edges;
    const Mesh& mesh = piece.geometry();
    if (previous == &mesh && (piece.shape != Shape::Imported || !imported.expired())) return edges;
    std::map<std::array<std::size_t, 2>, OutlineEdge> adjacency;
    for (const auto& f : mesh.triangles) {
        const Vec3 normal = unitNormal(mesh.vertices[f[0]], mesh.vertices[f[1]], mesh.vertices[f[2]]);
        for (int i = 0; i < 3; ++i) {
            const auto a = f[i], b = f[(i+1)%3];
            const std::array<std::size_t, 2> ends{std::min(a,b), std::max(a,b)};
            auto& edge = adjacency[ends];
            edge.ends = ends;
            if (edge.faces == 0) edge.first = normal;
            else edge.second = normal;
            ++edge.faces;
        }
    }
    edges.clear();
    for (const auto& entry : adjacency) {
        const auto& edge = entry.second;
        // 共面的两三角之间没有可见折线，四边面剖分对角线也因此自动消失。
        if (edge.faces != 2 || std::abs(dot(edge.first, edge.second)) < 1.0 - 1e-9)
            edges.push_back(edge);
    }
    previous = &mesh;
    imported = piece.importedGeometry;
    return edges;
}

void drawMeshSelection(const Workpiece& piece, const Vec3& eye) {
    const Mesh& mesh = piece.geometry();
    const Vec3 localEye = toLocalVector(eye, piece);
    glDepthFunc(GL_LEQUAL);
    glDepthRange(0, .999999);
    glBegin(GL_LINES);
    for (const OutlineEdge& edge : outlineEdges(piece)) {
        const bool silhouette = (dot(edge.first, localEye) > 0) != (dot(edge.second, localEye) > 0);
        if (edge.faces != 2 || silhouette || dot(edge.first, edge.second) < .85) {
            glVertex3dv(mesh.vertices[edge.ends[0]].data());
            glVertex3dv(mesh.vertices[edge.ends[1]].data());
        }
    }
    glEnd();
    glDepthRange(0, 1);
    glDepthFunc(GL_LESS);
}

constexpr double miss = std::numeric_limits<double>::infinity();
constexpr double hitTolerance = 1e-11;

struct Ray { Vec3 origin, direction; };

// 将 [entry, exit] 与两平行面之间的射线区间取交。
bool clipSlab(double origin, double direction, double low, double high,
              double& entry, double& exit) {
    if (std::abs(direction) < hitTolerance) {
        return origin >= low - hitTolerance && origin <= high + hitTolerance;
    }
    const double a = (low - origin) / direction, b = (high - origin) / direction;
    entry = std::max(entry, std::min(a, b));
    exit = std::min(exit, std::max(a, b));
    return entry <= exit + hitTolerance;
}

double meshHitDistance(const Ray& ray, const Mesh& mesh) {
    double nearest = miss;
    for (const auto& f : mesh.triangles) {
        const Vec3& a = mesh.vertices[f[0]];
        const Vec3 edge1 = difference(mesh.vertices[f[1]], a);
        const Vec3 edge2 = difference(mesh.vertices[f[2]], a);
        const Vec3 p = crossProduct(ray.direction, edge2);
        const double determinant = dot(edge1, p);
        const double tolerance = 1e-14 * std::hypot(edge1[0],edge1[1],edge1[2])
                                       * std::hypot(p[0],p[1],p[2]);
        if (std::abs(determinant) <= tolerance) continue;
        const Vec3 offset = difference(ray.origin, a);
        const double u = dot(offset, p) / determinant;
        if (u < -hitTolerance || u > 1 + hitTolerance) continue;
        const Vec3 q = crossProduct(offset, edge1);
        const double v = dot(ray.direction, q) / determinant;
        if (v < -hitTolerance || u+v > 1 + hitTolerance) continue;
        const double distance = dot(edge2, q) / determinant;
        if (distance >= 0) nearest = std::min(nearest, distance);
    }
    return nearest;
}

double cylinderHitDistance(const Ray& ray) {
    double entry = 0, exit = miss;
    if (!clipSlab(ray.origin[1], ray.direction[1], 0, cylinderHeight, entry, exit)) return miss;
    const double ox = ray.origin[0], oz = ray.origin[2];
    const double dx = ray.direction[0], dz = ray.direction[2];
    const double a = dx * dx + dz * dz;
    const double radius2 = cylinderRadius * cylinderRadius;
    if (a < hitTolerance * hitTolerance) {
        return ox * ox + oz * oz <= radius2 + hitTolerance ? entry : miss;
    }
    // 将圆心投影到水平射线，再分别向两边取半弦。叉积给出射线与圆心的距离。
    const double cross = ox * dz - oz * dx;
    const double discriminant = a * radius2 - cross * cross;
    if (discriminant < -a * hitTolerance) return miss;
    const double middle = -(ox * dx + oz * dz) / a;
    const double halfChord = std::sqrt(std::max(0.0, discriminant)) / a;
    entry = std::max(entry, middle - halfChord);
    exit = std::min(exit, middle + halfChord);
    return entry <= exit + hitTolerance ? entry : miss;
}

}  // namespace

std::array<unsigned char,3> baseColor(const Workpiece& piece) {
    if (piece.appearance.color) return *piece.appearance.color;
    const Color color = meshColor(piece.shape);
    return {static_cast<unsigned char>(color.r), static_cast<unsigned char>(color.g),
            static_cast<unsigned char>(color.b)};
}

void Camera::orbit(double dx, double dy) {
    azimuthDegrees = std::fmod(azimuthDegrees - dx * .5, 360.0);
    if (azimuthDegrees < 0) azimuthDegrees += 360.0;
    elevationDegrees = std::clamp(elevationDegrees + dy * .5, 5.0, 85.0);
}

void Camera::pan(double dx, double dy, int width, int height) {
    if (width <= 0 || height <= 0) return;
    const Basis basis = basisFor(*this);
    const double unitsPerPixel = 2 * projectionFor(width, height, magnification).halfHeight / height;
    for (int axis = 0; axis < 3; ++axis) {
        target[axis] += unitsPerPixel * (-dx * basis.right[axis] + dy * basis.up[axis]);
    }
}

void Camera::zoom(double wheelSteps) {
    magnification = std::clamp(magnification * std::pow(1.2, wheelSteps), .125, 64.0);
}

void Camera::zoomAt(double wheelSteps, int x, int y, int width, int height) {
    if (x < 0 || x >= width || y < 0 || y >= height) return;
    const double previous = magnification;
    zoom(wheelSteps);
    // 缩放后抵消鼠标下物点本应发生的屏幕位移，达到倍率限值时位移为零。
    const double correction = 1.0 - magnification / previous;
    pan((x + .5 - width / 2.0) * correction, (y + .5 - height / 2.0) * correction,
        width, height);
}

void Camera::fit(const Simulation& simulation, int width, int height, const WorkshopWall* wall) {
    if (width <= 0 || height <= 0) return;
    const Basis basis = basisFor(*this);
    const auto parts = sceneWallParts(wall);
    const Range x = projectedRange(simulation, basis.right, parts);
    const Range y = projectedRange(simulation, basis.up, parts);
    const View base = projectionFor(width, height, 1.0);
    constexpr double margin = 1.12;
    magnification = std::min(2 * base.halfWidth / (x.high - x.low),
                             2 * base.halfHeight / (y.high - y.low)) / margin;
    // 屏幕上取包围矩形的中心，深度以设备中部为基准，后续仍绕设备环绕。
    const double depth = (beltTop / 2) * basis.eye[1];
    for (int axis = 0; axis < 3; ++axis) {
        target[axis] = (x.low + x.high) / 2 * basis.right[axis]
                     + (y.low + y.high) / 2 * basis.up[axis] + depth * basis.eye[axis];
    }
}

void drawScene(int width, int height, const Simulation& simulation, std::optional<PieceId> selected,
               const Camera& camera, const Light& light, bool shadowsEnabled, const WorkshopWall* wall) {
    if (width <= 0 || height <= 0) return;
    glViewport(0,0,width,height);
    glClearColor(.882f,.906f,.906f,1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);  // 表面等深时，保留先绘制的工件。
    const Basis basis = basisFor(camera);
    const View view = projectionFor(width,height,camera.magnification);
    const auto parts = sceneWallParts(wall);
    const Range depth = projectedRange(simulation, basis.eye, parts);
    const double front = std::max(eyeDistance, depth.high + 2);
    const double back = std::min(-eyeDistance, depth.low - 2);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(-view.halfWidth,view.halfWidth,-view.halfHeight,view.halfHeight,1,front-back);
    glMatrixMode(GL_MODELVIEW);
    // 矩阵以列优先排列；每个世界坐标投影到相机的右、上、朝眼睛三个方向。
    const double rotation[] = {
        basis.right[0],basis.up[0],basis.eye[0],0,
        basis.right[1],basis.up[1],basis.eye[1],0,
        basis.right[2],basis.up[2],basis.eye[2],0,
        0,0,0,1
    };
    glLoadIdentity();
    // 正交视图只需目标的屏幕分量；任意平移再旋转也不会把设备挤出深度裁剪范围。
    glTranslated(-dot(camera.target,basis.right),-dot(camera.target,basis.up),-front);
    glMultMatrixd(rotation);
    drawFloor();
    configureLight(light);
    applyFinish(Finish::Matte);
    if (parts) drawWorkshopWall(*parts);
    drawConveyor();
    if (shadowsEnabled) drawBeltShadows(simulation, light);
    glLightModeli(GL_LIGHT_MODEL_TWO_SIDE, GL_TRUE); // 导入的开放三角面也能从背面受光。
    for (const Workpiece& piece : simulation.pieces) {
        glPushMatrix();
        glTranslated(piece.currentX, beltTop, 0);
        drawMesh(piece);
        if (piece.shape == Shape::Carton) {
            glRotated(piece.angleDegrees, 0, 1, 0);
            glScaled(piece.lengthScale, 1, 1);
            drawCartonLabel();
        }
        glPopMatrix();
    }
    glLightModeli(GL_LIGHT_MODEL_TWO_SIDE, GL_FALSE);
    glDisable(GL_LIGHTING);
    glDisable(GL_COLOR_MATERIAL);
    glDisable(GL_NORMALIZE);
    const Workpiece* active = selected ? simulation.findPiece(*selected) : nullptr;
    if (active) {
        tint(selectionColor);
        glLineWidth(3);
        glPushMatrix();
        applyPieceTransform(*active);
        if (active->shape == Shape::Carton) drawCartonSelection();
        else if (active->shape == Shape::Cylinder) drawCylinderSelection(*active, basis.eye);
        else drawMeshSelection(*active, basis.eye);
        glPopMatrix();
        glLineWidth(1);
    }
}

std::optional<PieceId> pickWorkpiece(int width, int height, int mouseX, int mouseY,
                                     const Simulation& simulation, const Camera& camera, const WorkshopWall* wall) {
    if (mouseX < 0 || mouseX >= width || mouseY < 0 || mouseY >= height) return std::nullopt;
    const Basis basis = basisFor(camera);
    const View view = projectionFor(width,height,camera.magnification);
    const auto parts = sceneWallParts(wall);
    const double front = std::max(eyeDistance, projectedRange(simulation, basis.eye, parts).high + 2);
    const double horizontal = dot(camera.target, basis.right)
                            + (2 * (mouseX+.5) / width - 1) * view.halfWidth;
    const double vertical = dot(camera.target, basis.up)
                          + (1 - 2 * (mouseY+.5) / height) * view.halfHeight;
    Vec3 origin{};
    for (int axis = 0; axis < 3; ++axis) {
        origin[axis] = horizontal * basis.right[axis] + vertical * basis.up[axis]
                     + front * basis.eye[axis];
    }
    std::optional<PieceId> closest;
    const Vec3 direction{-basis.eye[0], -basis.eye[1], -basis.eye[2]};
    // 与先画墙的深度测试一致，仅允许位于最近建筑表面前方的工件取得选择。
    double nearest = parts ? wallHitDistance(*parts,origin,direction) : miss;
    for (const Workpiece& piece : simulation.pieces) {
        const Vec3 relativeOrigin{origin[0] - piece.currentX, origin[1] - beltTop, origin[2]};
        // 局部方向保留缩放后的长度，交点参数仍是原世界射线上的距离，可跨工件比较。
        const Ray ray{toLocalVector(relativeOrigin, piece), toLocalVector(direction, piece)};
        // 老式圆柱沿用解析曲面边界；其他工件逐个求实际三角面，支持双面 OBJ。
        const double distance = piece.shape == Shape::Cylinder
            ? cylinderHitDistance(ray) : meshHitDistance(ray, piece.geometry());
        // 与 GL_LESS 的先绘制者约定一致，消去等深表面逆变换带来的数值尾差。
        if (distance < nearest - hitTolerance) {
            closest = piece.id;
            nearest = distance;
        }
    }
    return closest;
}

}  // namespace workshop
