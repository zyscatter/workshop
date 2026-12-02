#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "obj.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cctype>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <string_view>

namespace workshop {
namespace {

bool resolveIndex(std::string_view token, std::size_t count, std::size_t& index) {
    if (token.empty()) return false;
    if (token.front() == '+') {
        token.remove_prefix(1);
        if (token.empty() || token.front() < '0' || token.front() > '9') return false;
    }
    long long value = 0;
    const auto result = std::from_chars(token.data(), token.data() + token.size(), value);
    if (result.ec != std::errc{} || result.ptr != token.data() + token.size() || value == 0)
        return false;
    const auto size = static_cast<long long>(count);
    if (value < -size || value > size) return false;
    index = static_cast<std::size_t>(value > 0 ? value - 1 : size + value);
    return true;
}

// OBJ 的 v、v/vt、v//vn、v/vt/vn 四种写法只把位置索引写入几何网格。
bool faceCorner(std::string_view token, const Mesh& mesh, std::size_t textures,
                std::size_t normals, std::size_t& vertex) {
    const auto slash = token.find('/');
    if (!resolveIndex(token.substr(0, slash), mesh.vertices.size(), vertex)) return false;
    if (slash == token.npos) return true;
    const auto suffix = token.substr(slash + 1);
    const auto second = suffix.find('/');
    std::size_t ignored;
    if (second == suffix.npos) return resolveIndex(suffix, textures, ignored);
    const auto texture = suffix.substr(0, second);
    return (texture.empty() || resolveIndex(texture, textures, ignored)) &&
           resolveIndex(suffix.substr(second + 1), normals, ignored);
}

using WideVector = std::array<long double, 3>;

WideVector cross(const WideVector& a, const WideVector& b) {
    return {a[1]*b[2] - a[2]*b[1], a[2]*b[0] - a[0]*b[2], a[0]*b[1] - a[1]*b[0]};
}

long double dot(const WideVector& a, const WideVector& b) {
    return a[0]*b[0] + a[1]*b[1] + a[2]*b[2];
}

bool appendFace(std::istringstream& row, Mesh& mesh, std::size_t textures,
                std::size_t normals, std::wstring& error) {
    std::array<std::size_t, 4> corners{};
    std::size_t count = 0;
    std::string token;
    while (row >> token) {
        if (count == corners.size()) { error = L"仅支持三角面和凸四边形面"; return false; }
        if (!faceCorner(token, mesh, textures, normals, corners[count])) {
            error = L"面的索引无效或越界，请检查已定义的顶点、纹理坐标及法线";
            return false;
        }
        ++count;
    }
    if (count < 3) { error = L"面至少需要三个顶点"; return false; }

    // 先把边归一到该面的量级，小模型与大模型共用同一组相对公差。
    std::array<WideVector, 4> edges{};
    long double scale = 0;
    for (std::size_t i = 0; i < count; ++i) {
        const auto& a = mesh.vertices[corners[i]];
        const auto& b = mesh.vertices[corners[(i + 1) % count]];
        for (int k = 0; k < 3; ++k) {
            edges[i][k] = static_cast<long double>(b[k]) - a[k];
            scale = std::max(scale, std::abs(edges[i][k]));
        }
    }
    if (scale == 0) { error = L"面上顶点重合"; return false; }
    for (std::size_t i = 0; i < count; ++i)
        for (auto& component : edges[i]) component /= scale;

    auto normal = cross(edges[0], edges[1]);
    const long double area = std::sqrt(dot(normal, normal));
    if (area <= 1e-12L) { error = L"面上的顶点重合或共线"; return false; }
    if (count == 4) {
        for (auto& component : normal) component /= area;
        if (std::abs(dot(normal, edges[3])) > 1e-9L) {
            error = L"四边形的顶点不共面";
            return false;
        }
        for (std::size_t i = 1; i < count; ++i) {
            if (dot(normal, cross(edges[i], edges[(i + 1) % count])) <= 1e-12L) {
                error = L"四边形需要按轮廓顺序给出四个严格凸的角";
                return false;
            }
        }
    }
    mesh.triangles.push_back({corners[0], corners[1], corners[2]});
    if (count == 4) mesh.triangles.push_back({corners[0], corners[2], corners[3]});
    return true;
}

bool readNumbers(std::istringstream& row, std::array<double, 3>& values,
                 int minimum, int maximum) {
    int count = 0;
    while (row >> std::ws && row.peek() != std::char_traits<char>::eof()) {
        if (count == maximum || !(row >> values[count]) || !std::isfinite(values[count]))
            return false;
        // 拒绝 "1.2.3" 等没有空白分隔的数。
        const int next = row.peek();
        if (next != std::char_traits<char>::eof() && !std::isspace(static_cast<unsigned char>(next)))
            return false;
        ++count;
    }
    return count >= minimum;
}

bool alignFloor(Mesh& mesh) {
    // 只留下真正属于面的顶点，文件中的孤立点不应改变底面或停车位置。
    const auto unused = std::numeric_limits<std::size_t>::max();
    std::vector<std::size_t> newIndex(mesh.vertices.size(), unused);
    double floor = std::numeric_limits<double>::max();
    for (const auto& tri : mesh.triangles) {
        for (const auto i : tri) {
            newIndex[i] = 0;
            floor = std::min(floor, mesh.vertices[i][1]);
        }
    }
    std::size_t next = 0;
    for (std::size_t i = 0; i < mesh.vertices.size(); ++i) {
        if (newIndex[i] == unused) continue;
        auto point = mesh.vertices[i];
        point[1] -= floor;
        if (!std::isfinite(point[1])) return false;
        newIndex[i] = next;
        mesh.vertices[next++] = point;
    }
    mesh.vertices.resize(next);
    for (auto& tri : mesh.triangles)
        for (auto& i : tri) i = newIndex[i];
    return true;
}

}  // namespace

bool loadObj(const std::filesystem::path& path, Mesh& out, std::wstring& error) {
    error.clear();
    std::ifstream file(path, std::ios::binary);
    if (!file) { error = L"无法打开 OBJ 文件"; return false; }
    Mesh mesh;
    std::size_t lineNumber = 0, textures = 0, normals = 0;
    std::string line;
    while (std::getline(file, line)) {
        ++lineNumber;
        if (lineNumber == 1 && line.compare(0, 3, "\xef\xbb\xbf") == 0) line.erase(0, 3);
        const auto comment = line.find('#');
        if (comment != line.npos) line.resize(comment);
        std::istringstream row(line);
        row.imbue(std::locale::classic());
        std::string op;
        if (!(row >> op)) continue;
        std::array<double, 3> values{};
        if (op == "v") {
            if (readNumbers(row, values, 3, 3)) mesh.vertices.push_back(values);
            else error = L"v 需要三个有限坐标";
        } else if (op == "vt") {
            if (readNumbers(row, values, 1, 3)) ++textures;
            else error = L"vt 需要一至三个有限坐标";
        } else if (op == "vn") {
            if (readNumbers(row, values, 3, 3)) ++normals;
            else error = L"vn 需要三个有限分量";
        } else if (op == "f") {
            appendFace(row, mesh, textures, normals, error);
        } else if (op != "o" && op != "g" && op != "s" && op != "mtllib" && op != "usemtl") {
            error = L"无法识别此 OBJ 指令，工件需要由三角面或凸四边形面构成";
        }
        if (!error.empty()) {
            error = L"第 " + std::to_wstring(lineNumber) + L" 行：" + error;
            return false;
        }
    }
    if (file.bad()) { error = L"读取 OBJ 文件时出错"; return false; }
    if (mesh.triangles.empty()) { error = L"OBJ 没有可用的面"; return false; }
    if (!alignFloor(mesh)) { error = L"模型高度超过可表示的数值范围"; return false; }
    out = std::move(mesh);
    return true;
}

bool saveObj(const std::filesystem::path& path, const Workpiece& piece, std::wstring& error) {
    error.clear();
    const auto& mesh = piece.geometry();
    if (mesh.triangles.empty()) { error = L"工件没有可导出的面"; return false; }
    auto folder = path.parent_path();
    if (folder.empty()) folder = L".";
    wchar_t temporary[MAX_PATH]{};
    // 在目标目录独占创建一个新临时文件，全部写完并关闭后才替换用户选定的文件。
    if (!GetTempFileNameW(folder.c_str(), L"wso", 0, temporary)) {
        error = L"无法在目标文件夹创建临时文件";
        return false;
    }
    std::ofstream file(std::filesystem::path(temporary), std::ios::binary | std::ios::trunc);
    file.imbue(std::locale::classic());
    file << "# Workshop workpiece\n" << std::setprecision(std::numeric_limits<double>::max_digits10);
    for (const auto& vertex : mesh.vertices) {
        const auto v = piece.transformedVertex(vertex);
        if (!std::isfinite(v[0]) || !std::isfinite(v[1]) || !std::isfinite(v[2])) {
            error = L"模型变换产生了无法表示的顶点";
            break;
        }
        file << "v " << v[0] << ' ' << v[1] << ' ' << v[2] << '\n';
    }
    if (error.empty()) {
        for (const auto& tri : mesh.triangles)
            file << "f " << tri[0] + 1 << ' ' << tri[1] + 1 << ' ' << tri[2] + 1 << '\n';
    }
    file.close();
    if (!file) error = L"无法完整写入 OBJ 文件";
    if (error.empty() && !MoveFileExW(temporary, path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        error = L"无法保存到选定路径，请检查文件权限或占用状态";
    if (!error.empty()) DeleteFileW(temporary);
    return error.empty();
}

}  // namespace workshop
