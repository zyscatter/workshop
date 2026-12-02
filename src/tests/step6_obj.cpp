#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "../obj.h"
#include "step6_check.h"

#include <chrono>
#include <cmath>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>

namespace {
using workshop::Mesh;
using workshop::Mode;
using workshop::Shape;
using workshop::Simulation;
namespace fs = std::filesystem;

struct ObjFiles {
    fs::path folder;
    fs::path specimen, exported, second;

    ObjFiles() {
        const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
        folder = fs::temp_directory_path() /
                 (L"workshop-obj-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(tick));
        if (!fs::create_directory(folder)) throw std::runtime_error("cannot create OBJ test directory");
        specimen = folder / L"外部模型.obj";
        exported = folder / L"我的六棱台.obj";
        second = folder / L"第二份.obj";
    }
    ~ObjFiles() {
        std::error_code ec;
        for (const auto& path : {specimen, exported, second, folder}) fs::remove(path, ec);
    }
};

void writeText(const fs::path& path, const std::string& content) {
    std::ofstream file(path, std::ios::binary);
    file << content;
    file.close();
    if (!file) throw std::runtime_error("cannot write OBJ test input");
}

std::string fileText(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) throw std::runtime_error("cannot read OBJ test output");
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

bool closeTo(double a, double b) { return std::abs(a - b) < 1e-10; }

void checkObjInput(const ObjFiles& files) {
    std::wstring error;
    Mesh mesh;
    const auto models = fs::path(L"assets") / "models";
    const bool loaded = workshop::loadObj(models / L"楔形.obj", mesh, error);
    step6Expect(loaded && error.empty(), "independently authored wedge opens");
    if (!loaded) return;
    step6Expect(mesh.vertices.size() == 6 && mesh.triangles.size() == 8,
                "two triangles and three quads give eight wedge triangles");
    step6Expect(closeTo(mesh.vertices[0][0], -.30) && closeTo(mesh.vertices[1][0], 1.15) &&
                closeTo(mesh.vertices[0][2], -.45) && closeTo(mesh.vertices[5][2], .45) &&
                mesh.vertices[0][1] == 0.0 && closeTo(mesh.vertices[5][1], 1.0),
                "input drops to the belt and preserves the asymmetric horizontal origin");
    const Mesh wedge = mesh;
    step6Expect(!workshop::loadObj(models / L"楔形-错误索引.obj", mesh, error) &&
                error.find(L"14") != std::wstring::npos && mesh.vertices == wedge.vertices &&
                mesh.triangles == wedge.triangles, "bad index reports its line and keeps previous geometry");
    step6Expect(!workshop::loadObj(files.folder / L"missing.obj", mesh, error) &&
                !error.empty() && mesh.vertices == wedge.vertices, "missing file preserves output");

    writeText(files.specimen, "\xef\xbb\xbf# UTF-8\r\no demo\r\n"
              "v 0 2 0\nv 2 2 0\nv 2 2 1\nv 0 2 1\nv 100 -100 100\n"
              "vt .1 .2\nvn 0 1 0\n f -5/1/1  +2//1  3/-1 4  # mixed face references\r\n");
    step6Expect(workshop::loadObj(files.specimen, mesh, error) && mesh.vertices.size() == 4 &&
                mesh.triangles.size() == 2 && mesh.vertices[0][1] == 0,
                "BOM, CRLF, comments, positive/negative slash indices and unused vertices");
    const Mesh valid = mesh;
    const std::string square = "v 0 0 0\nv 1 0 0\nv 1 1 0\nv 0 1 0\n";
    const auto reject = [&](const std::string& source, const char* label) {
        writeText(files.specimen, source);
        step6Expect(!workshop::loadObj(files.specimen, mesh, error) && !error.empty() &&
                    mesh.vertices == valid.vertices && mesh.triangles == valid.triangles, label);
    };
    reject(square + "f 0 2 3\n", "zero index rejected");
    reject(square + "f -5 2 3\n", "negative index outside input rejected");
    reject(square + "f 1/1 2 3\n", "missing texture coordinates rejected");
    reject(square + "f 1//1 2 3\n", "missing normal rejected");
    reject(square + "f 1/a/2 2 3\n", "malformed slash index rejected");
    reject(square + "f 1 2 3 4 1\n", "unsupported n-gon rejected");
    reject(square + "f 1 3 2 4\n", "self-crossing quadrilateral rejected");
    reject("v 0 0 0\nv 3 0 0\nv 1 .2 0\nv 0 1 0\nf 1 2 3 4\n", "concave quad rejected");
    reject("v 0 0 0\nv 1 0 0\nv 1 1 0\nv 0 1 .1\nf 1 2 3 4\n", "nonplanar quad rejected");
    reject("v 0 0 0\nv 1 0 0\nv 2 0 0\nf 1 2 3\n", "zero-area triangle rejected");
    reject("v nan 0 0\nf 1 1 1\n", "nonfinite coordinate rejected");
    reject("v 1.2.3 1 2\n", "numbers lacking a separator rejected");
    reject(square, "mesh without faces rejected");
}

void checkObjRoundTrip(const ObjFiles& files) {
    Simulation before;
    const auto id = before.addPiece(Shape::HexFrustum);
    step6Expect(id.has_value(), "hexagonal frustum can be created for export");
    if (!id) return;
    before.adjustStart(*id, 2.0 - before.findPiece(*id)->startX);
    before.transformPiece(*id, 2, 2);
    const auto* frustum = before.findPiece(*id);
    step6Expect(closeTo(frustum->startX, 2.0) && frustum->lengthScale == 1.5 && frustum->angleDegrees == 30,
                "export subject is 1.5x at thirty degrees and leading");
    std::wstring error;
    writeText(files.exported, "# existing file");
    const bool saved = workshop::saveObj(files.exported, *frustum, error);
    step6Expect(saved && error.empty(), "Chinese filename and atomic replacement succeed");
    if (!saved) return;
    Mesh loaded;
    const bool reopened = workshop::loadObj(files.exported, loaded, error);
    step6Expect(reopened && loaded.triangles == frustum->geometry().triangles &&
                loaded.vertices.size() == frustum->geometry().vertices.size(),
                "newly opened OBJ preserves frustum vertices and triangles");
    if (!reopened || loaded.vertices.size() != frustum->geometry().vertices.size()) return;
    bool same = true;
    const double c = std::sqrt(3.0) / 2;
    for (std::size_t i = 0; i < loaded.vertices.size(); ++i) {
        const auto& p = frustum->geometry().vertices[i];
        const auto& q = loaded.vertices[i];
        same = same && closeTo(q[0], c * 1.5*p[0] + .5*p[2]) && closeTo(q[1], p[1]) &&
                       closeTo(q[2], -.5 * 1.5*p[0] + c*p[2]);
    }
    step6Expect(same, "all vertices bake X stretch then Y rotation; no placement translation");
    before.adjustStart(*id, -.5);
    step6Expect(workshop::saveObj(files.second, *before.findPiece(*id), error) &&
                fileText(files.second) == fileText(files.exported), "changing placement gives identical OBJ bytes");
    before.adjustStart(*id, .5);
    before.toggleRun();
    before.advance(20);
    const double oldStop = before.findPiece(*id)->currentX;
    Simulation after;
    // 六棱台来自一次新启动，先增删一件让新编号与导出时有明显区别。
    const auto spare = after.addPiece(Shape::Cube);
    if (spare) after.removePiece(*spare);
    const auto imported = after.addImported(loaded);
    step6Expect(imported && *imported != *id, "fresh simulation assigns the imported mesh a new ID");
    if (!imported) return;
    after.adjustStart(*imported, 2.0 - after.findPiece(*imported)->startX);
    const auto* restored = after.findPiece(*imported);
    step6Expect(closeTo(restored->startX, 2.0) && restored->lengthScale == 1 && restored->angleDegrees == 0,
                "reimport starts at original placement with baked shape and neutral edit values");
    after.toggleRun();
    after.advance(20);
    step6Expect(before.mode == Mode::Paused && after.mode == Mode::Paused &&
                closeTo(oldStop, after.findPiece(*imported)->currentX) &&
                closeTo(before.findPiece(2)->currentX, after.findPiece(2)->currentX),
                "reload reproduces leading stop and shared belt displacement");

    // 保持目标文件被另一方打开；系统必须拒绝替换，原文件字节完整。
    HANDLE locked = CreateFileW(files.exported.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (locked == INVALID_HANDLE_VALUE) throw std::runtime_error("could not lock existing OBJ");
    const bool overwrite = workshop::saveObj(files.exported, *after.findPiece(*imported), error);
    CloseHandle(locked);
    step6Expect(!overwrite && !error.empty() && fileText(files.exported) == fileText(files.second),
                "failed overwrite preserves the existing OBJ");
    step6Expect(std::distance(fs::directory_iterator(files.folder), fs::directory_iterator{}) == 3,
                "failed save leaves no temporary files in the chosen folder");
}

}  // namespace

void testStep6Obj() {
    ObjFiles files;
    checkObjInput(files);
    checkObjRoundTrip(files);
}
