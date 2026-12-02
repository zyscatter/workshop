#include "shadow.h"

#include <algorithm>
#include <cmath>

namespace workshop {
namespace {

// 先保留分子与分母。点与灯等高时 w 为零，这时仍能安全地裁切。
struct ProjectedVertex { long double x, z, w; };
struct ClipPlane {
    long double x, z, w, offset;
    long double distance(const ProjectedVertex& p) const {
        return x*p.x + z*p.z + w*p.w + offset;
    }
};

void clipPolygon(std::vector<ProjectedVertex>& points, std::vector<ProjectedVertex>& scratch,
                 const ClipPlane& plane) {
    if (std::all_of(points.begin(), points.end(), [&](const auto& p) { return plane.distance(p) >= 0; })) return;
    scratch.clear();
    auto previous = points.back();
    long double a = plane.distance(previous);
    for (const auto& current : points) {
        const long double b = plane.distance(current);
        if ((a < 0 && b > 0) || (a > 0 && b < 0)) {
            // 用两侧到边界的距离作权重，两顶点顺序互换也会给出同一交点。
            scratch.push_back({(a*current.x - b*previous.x)/(a-b),
                               (a*current.z - b*previous.z)/(a-b),
                               (a*current.w - b*previous.w)/(a-b)});
        }
        if (b >= 0) scratch.push_back(current);
        previous = current;
        a = b;
    }
    points.swap(scratch);
}

ShadowPolygon beltCoordinates(const std::vector<ProjectedVertex>& clipped) {
    ShadowPolygon points;
    points.reserve(clipped.size());
    for (const auto& p : clipped) {
        // 齐次带边已裁好，clamp 只消除除法后的边界舍入差。
        const ShadowPoint q{std::clamp(static_cast<double>(p.x/p.w), -beltSurfaceHalfX, beltSurfaceHalfX),
                            std::clamp(static_cast<double>(p.z/p.w), -beltSurfaceHalfZ, beltSurfaceHalfZ)};
        if (points.empty() || points.back() != q) points.push_back(q);
    }
    if (points.size() > 1 && points.front() == points.back()) points.pop_back();
    double twiceArea = 0;
    for (std::size_t i = 2; i < points.size(); ++i) {
        const auto& a = points.front();
        const auto& b = points[i-1];
        const auto& c = points[i];
        twiceArea += (b[0]-a[0])*(c[1]-a[1]) - (c[0]-a[0])*(b[1]-a[1]);
    }
    if (std::abs(twiceArea) <= 1e-15) points.clear();
    return points;
}

} // namespace

std::vector<ShadowPolygon> beltShadowPolygons(const Simulation& simulation, const Light& light) {
    std::vector<ShadowPolygon> shadows;
    const long double height = static_cast<long double>(light.position[1]) - beltSurfaceY;
    if (!(height > positionTolerance) || !(light.intensity > 0)) return shadows;

    // 以带面为 y=0，仅 0 <= 顶点高度 < 灯高 的部分可能遮住向上的接收面。
    // 在 w 接近零处留极薄的裁切面，再在除法前与带面四条边求交。
    const ClipPlane planes[] = {{0,0,-1,height}, {0,0,1,-height*1e-12L},
                                {1,0,beltSurfaceHalfX,0}, {-1,0,beltSurfaceHalfX,0},
                                {0,1,beltSurfaceHalfZ,0}, {0,-1,beltSurfaceHalfZ,0}};
    std::vector<ProjectedVertex> vertices, clipped, scratch;
    clipped.reserve(9);
    scratch.reserve(9);
    for (const auto& piece : simulation.pieces) {
        const Mesh& mesh = piece.geometry();
        const auto rotation = yRotation(piece.angleDegrees);
        vertices.clear();
        vertices.reserve(mesh.vertices.size());
        for (const auto& local : mesh.vertices) {
            const auto v = transformMeshVertex(local, piece.lengthScale, rotation);
            const long double x = static_cast<long double>(v[0]) + piece.currentX;
            const long double y = v[1];
            // 光线从 L 经过顶点，在带面落点的 X = (H*x - y*Lx)/(H-y)，Z 同理。
            vertices.push_back({height*x - y*light.position[0],
                                height*v[2] - y*light.position[2], height-y});
        }
        for (const auto& face : mesh.triangles) {
            clipped = {vertices[face[0]], vertices[face[1]], vertices[face[2]]};
            for (const auto& plane : planes) {
                clipPolygon(clipped, scratch, plane);
                if (clipped.size() < 3) break;
            }
            if (clipped.size() < 3) continue;
            ShadowPolygon polygon = beltCoordinates(clipped);
            if (!polygon.empty()) shadows.push_back(std::move(polygon));
        }
    }
    return shadows;
}

} // namespace workshop
