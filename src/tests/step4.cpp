#include "../scene.h"

#include <cmath>
#include <iostream>
#include <optional>
#include <string>

namespace {
using workshop::Mode;
using workshop::PieceId;
using workshop::Shape;
using workshop::Simulation;
using workshop::TransformResult;

int checks = 0, failures = 0;

void expect(bool condition, const std::string& label) {
    ++checks;
    if (!condition) {
        ++failures;
        std::cerr << "FAIL " << label << '\n';
    }
}

bool near(double value, double expected) {
    return std::abs(value - expected) < 1e-9;
}

bool hasPose(const Simulation& s, PieceId id, double start, double current, double scale, int angle) {
    const auto* p = s.findPiece(id);
    return p && near(p->startX, start) && near(p->currentX, current) &&
           near(p->lengthScale, scale) && p->angleDegrees == angle;
}

bool hasExtent(const Simulation& s, PieceId id, double expected) {
    const auto* p = s.findPiece(id);
    return p && near(p->halfExtentX(), expected);
}

void testTwoCartonRuns() {
    Simulation s;
    s.adjustStart(1, 5.5);
    for (int i = 1; i <= 4; ++i) {
        const auto result = s.transformPiece(1, 1, 0);
        expect(result == TransformResult::Applied && hasPose(s, 1, 2, 2, 1.0 + 0.25 * i, 0),
               "length increases by original quarter " + std::to_string(i));
    }
    expect(hasExtent(s, 1, 1.0) && hasPose(s, 2, 0, 0, 1.0, 0), "only selected carton is stretched");
    s.toggleRun();
    s.advance(1.0);
    expect(s.mode == Mode::Running && hasPose(s, 1, 2, 3, 2, 0) && hasPose(s, 2, 0, 1, 1, 0),
           "both travel one unit");
    s.advance(10.0);
    expect(s.mode == Mode::Paused && hasPose(s, 1, 2, 4, 2, 0) && hasPose(s, 2, 0, 2, 1, 0),
           "long carton stops at 4.00 and cylinder at 2.00");
    s.reset();
    expect(s.mode == Mode::Editing && hasPose(s, 1, 2, 2, 2, 0) && hasPose(s, 2, 0, 0, 1, 0),
           "first reset preserves the stretch");
    for (int i = 1; i <= 6; ++i) {
        const auto result = s.transformPiece(1, 0, 1);
        expect(result == TransformResult::Applied && hasPose(s, 1, 2, 2, 2, 15 * i),
               "one rotation step " + std::to_string(i));
    }
    expect(hasExtent(s, 1, 0.44), "90 degrees puts the carton short edge along the belt");
    s.toggleRun();
    s.advance(2.55);
    expect(s.mode == Mode::Running && hasPose(s, 1, 2, 4.55, 2, 90), "still moving at 4.55");
    s.advance(1.0);
    expect(s.mode == Mode::Paused && hasPose(s, 1, 2, 4.56, 2, 90) && hasPose(s, 2, 0, 2.56, 1, 0),
           "rotated carton stops at 4.56 and cylinder at 2.56");
    s.reset();
    expect(s.mode == Mode::Editing && hasPose(s, 1, 2, 2, 2, 90) && hasPose(s, 2, 0, 0, 1, 0),
           "second reset preserves both transformations");
}

void testEditRules() {
    Simulation s;
    expect(s.transformPiece(99, 1, 1) == TransformResult::Unchanged && s.pieces.size() == 2,
           "unknown id");
    expect(s.transformPiece(1, 0, 0) == TransformResult::Unchanged, "zero-step edit");
    s.transformPiece(1, -1, 0);
    s.transformPiece(1, -1, 0);
    expect(hasPose(s, 1, -3.5, -3.5, 0.5, 0), "minimum scale reached");
    expect(s.transformPiece(1, -1, 0) == TransformResult::Unchanged &&
           hasPose(s, 1, -3.5, -3.5, 0.5, 0), "minimum scale holds");
    for (int i = 0; i < 6; ++i) s.transformPiece(1, 1, 0);
    expect(s.transformPiece(1, 1, 0) == TransformResult::Unchanged &&
           hasPose(s, 1, -3.5, -3.5, 2.0, 0), "maximum scale holds");
    s.transformPiece(1, 0, -1);
    expect(hasPose(s, 1, -3.5, -3.5, 2.0, 345), "negative rotation wraps from 0 to 345");
    s.transformPiece(1, 0, 1);
    expect(hasPose(s, 1, -3.5, -3.5, 2.0, 0), "positive rotation wraps from 345 to 0");
    for (int i = 0; i < 24; ++i) s.transformPiece(1, 0, 1);
    expect(hasPose(s, 1, -3.5, -3.5, 2.0, 0) && hasExtent(s, 1, 1.0), "full revolution");
    s.toggleRun();
    s.advance(0.5);
    expect(s.transformPiece(1, -1, 1) == TransformResult::Unchanged &&
           hasPose(s, 1, -3.5, -3, 2, 0), "no transform while running");
    s.toggleRun();
    expect(s.transformPiece(2, 1, -1) == TransformResult::Unchanged &&
           hasPose(s, 2, 0, 0.5, 1, 0), "no transform while paused");
    s.reset();
    for (int sign : {-1, 1}) {
        Simulation edge;
        edge.adjustStart(1, sign * 20.0);
        const double x = sign * 4.5;
        expect(edge.transformPiece(1, 1, 0) == TransformResult::OutOfBounds &&
               hasPose(edge, 1, x, x, 1, 0), "stretch at end rejected " + std::to_string(sign));
        expect(edge.transformPiece(1, 0, sign) == TransformResult::OutOfBounds &&
               hasPose(edge, 1, x, x, 1, 0), "rotate at end rejected " + std::to_string(sign));
        expect(edge.transformPiece(1, 1, sign) == TransformResult::OutOfBounds &&
               hasPose(edge, 1, x, x, 1, 0), "two-part edit leaves both values intact " + std::to_string(sign));
    }
    // 转动单独能成功，最终组合却越界；不得先提交这个合法的子操作。
    Simulation atomic;
    atomic.adjustStart(1, 7.8);  // 纸箱中心 4.30，15° 原尺寸半长约 0.597。
    expect(atomic.transformPiece(1, 1, 1) == TransformResult::OutOfBounds &&
           hasPose(atomic, 1, 4.3, 4.3, 1, 0), "no partial edit when only combined extent exceeds limit");
    expect(atomic.transformPiece(1, 0, 1) == TransformResult::Applied &&
           hasPose(atomic, 1, 4.3, 4.3, 1, 15), "rotation alone fits at 4.30");
    Simulation tangent;
    tangent.adjustStart(1, 7.5);
    expect(tangent.transformPiece(1, 4, 0) == TransformResult::Applied &&
           hasPose(tangent, 1, 4, 4, 2, 0) && tangent.atEnd(), "stretch can touch the end exactly");
    tangent.transformPiece(1, -1, 0);
    tangent.toggleRun();
    tangent.advance(1.0);
    expect(tangent.mode == Mode::Paused && hasPose(tangent, 1, 4, 4.125, 1.75, 0) &&
           hasPose(tangent, 2, 0, 0.125, 1, 0), "shrinking at end gives both pieces room to run");

    Simulation symmetric;
    symmetric.transformPiece(1, 1, 11);  // 1.25 倍、165°，推到右端后逐次按 E。
    symmetric.adjustStart(1, 100.0);
    const double x = symmetric.findPiece(1)->startX;
    symmetric.transformPiece(1, 0, 1);
    const bool roomAt180 = !symmetric.atEnd();
    symmetric.transformPiece(1, 0, 1);
    symmetric.toggleRun();
    expect(roomAt180 && symmetric.atEnd() && symmetric.mode == Mode::Paused &&
           hasPose(symmetric, 1, x, x, 1.25, 195), "symmetric 195 degree pose still touches the end");
}

void testObliqueExtents() {
    // 45° 纸箱的半长是角点在 X 上的投影；圆柱用椭圆沿 X 的支撑半径。
    const double boxHalf = (1.0 + 0.44) / std::sqrt(2.0);
    const double ellipseHalf = std::sqrt((0.8 * 0.8 + 0.4 * 0.4) / 2.0);
    Simulation box;
    box.transformPiece(1, 4, 3);
    expect(hasExtent(box, 1, boxHalf), "oblique carton half-extent");
    box.transformPiece(1, 0, 12);
    expect(hasExtent(box, 1, boxHalf), "225 degree carton has the same projected half-extent");
    box.transformPiece(1, 0, -12);
    box.adjustStart(1, 100);
    expect(hasPose(box, 1, 5 - boxHalf, 5 - boxHalf, 2, 45), "carton right movement clamp");
    box.adjustStart(1, -0.25);
    expect(hasPose(box, 1, 3.75, 3.75, 2, 45), "from oblique right limit to nearest inner mark");
    box.adjustStart(1, -100);
    expect(hasPose(box, 1, -5 + boxHalf, -5 + boxHalf, 2, 45), "carton left movement clamp");
    // 纸箱左缘贴 -5，选最靠左的空位时新圆柱中心应在纸箱右缘再加半径 0.4 处。
    const double newCylinder = -5.0 + 2 * boxHalf + 0.4;
    expect(box.addPiece(Shape::Cylinder) == 3 && hasPose(box, 3, newCylinder, newCylinder, 1, 0),
           "first new piece clears the rotated and stretched carton");

    Simulation roll;
    roll.transformPiece(2, 4, 0);
    expect(hasExtent(roll, 2, 0.8), "ellipse at 0 degrees");
    roll.transformPiece(2, 0, 6);
    expect(hasExtent(roll, 2, 0.4), "ellipse at 90 degrees");
    roll.transformPiece(2, 0, -3);
    expect(hasExtent(roll, 2, ellipseHalf), "ellipse at 45 degrees");
    roll.toggleRun();
    roll.advance(50);
    const double stop = 5.0 - ellipseHalf;
    expect(roll.mode == Mode::Paused && hasPose(roll, 2, 0, stop, 2, 45) &&
           hasPose(roll, 1, -3.5, -3.5 + stop, 1, 0), "oblique cylinder determines 4.37 stop");
    roll.reset();
    expect(hasPose(roll, 2, 0, 0, 2, 45), "ellipse rotation and stretch survive reset");
    roll.removePiece(1);
    roll.adjustStart(2, -100);
    const double newCarton = -5.0 + 2 * ellipseHalf + 0.5;
    expect(roll.addPiece(Shape::Carton) == 3 && hasPose(roll, 3, newCarton, newCarton, 1, 0),
           "first new carton clears the oblique ellipse");
}

void expectPick(const Simulation& s, int x, int y, std::optional<PieceId> expected, const char* label) {
    const auto actual = workshop::pickWorkpiece(960, 480, x, y, s);
    expect(actual == expected, label);
    if (actual != expected) {
        std::cerr << "  pixel (" << x << ", " << y << "), expected id " << expected.value_or(0)
                  << ", actual id " << actual.value_or(0) << " (0 = empty)\n";
    }
}

void testTransformedPicking() {
    // 像素取自独立正向投影。所有样点均远离轮廓，不复用拾取函数构造预期结果。
    Simulation box;
    box.adjustStart(1, 5.5);
    expectPick(box, 559, 158, std::nullopt, "original carton misses future extension");
    box.transformPiece(1, 4, 0);
    expectPick(box, 559, 158, 1, "top face of the stretched carton");
    expectPick(box, 682, 141, std::nullopt, "unrotated carton misses future turned face");
    box.transformPiece(1, 0, 6);
    expectPick(box, 559, 158, std::nullopt, "90 degree turn clears old extension");
    expectPick(box, 682, 141, 1, "top face after 90 degree turn");

    Simulation roll;
    expectPick(roll, 443, 123, std::nullopt, "original circle misses future ellipse cap");
    roll.transformPiece(2, 4, 3);
    expectPick(roll, 443, 123, 2, "extended top of 45 degree ellipse");
    expectPick(roll, 422, 177, 2, "side of 45 degree ellipse");
    // 顶盖约以 (480,123) 为中心，外接矩形的半宽约 62，半高约 19。
    expectPick(roll, 423, 112, std::nullopt, "inside cap bounding rectangle but outside ellipse");
    roll.transformPiece(2, 0, -6);
    expectPick(roll, 422, 177, std::nullopt, "opposite yaw clears the old ellipse side");

    // 两只同形纸箱。#1 中心 0、倍率 2、转 +45°；#3 中心 0.5、倍率 0.75、转 -30°。
    Simulation overlap;
    overlap.removePiece(2);
    overlap.adjustStart(1, 3.5);
    overlap.addPiece(Shape::Carton);
    overlap.adjustStart(3, 5.0);
    overlap.transformPiece(1, 4, 3);
    overlap.transformPiece(3, -1, -2);
    expectPick(overlap, 478, 185, 1, "both sides cover the pixel, first transformed carton nearer");
    expectPick(overlap, 490, 188, 3, "both sides cover the pixel, second transformed carton nearer");
    expectPick(overlap, 508, 137, 1, "coplanar transformed carton tops keep first draw order");
    overlap.removePiece(1);
    expectPick(overlap, 508, 137, 3, "same top pixel after first carton removed");
}
void testPickingAcrossMotion() {
    Simulation s;
    s.adjustStart(1, 5.5);
    s.transformPiece(1, 4, 6);  // #1 从 2.00 出发，2.00 倍，90°；#2 从 0.00 出发。
    // 固定 960×480 视图，在纸箱的起点、中途和终点各取一个只会点中该处箱面的像素。
    expectPick(s, 682, 141, 1, "turned carton at its edited start");
    expectPick(s, 754, 159, std::nullopt, "future mid-run carton pixel is initially empty");

    s.toggleRun();
    s.advance(1.0);
    expectPick(s, 682, 141, std::nullopt, "moving turned carton clears the start pixel");
    expectPick(s, 754, 159, 1, "pick moving turned carton at current position");
    s.toggleRun();
    s.advance(5.0);
    expect(s.mode == Mode::Paused && hasPose(s, 1, 2, 3, 2, 90),
           "paused turned carton keeps its position and shape for five seconds");
    expectPick(s, 754, 159, 1, "paused turned carton remains pickable");

    s.toggleRun();
    s.advance(3.0);
    expectPick(s, 754, 159, std::nullopt, "resumed carton clears the middle pixel");
    expectPick(s, 868, 186, 1, "pick turned carton at the belt end");
    s.reset();
    expectPick(s, 868, 186, std::nullopt, "reset clears the end pixel");
    expectPick(s, 682, 141, 1, "reset restores the original turned-carton hit");
}

void testLeaderChangesAfterRotation() {
    Simulation s;
    s.adjustStart(1, 5.5);  // 纸箱中心 2.00，圆柱中心 2.25，保持这两个起点做两轮对照。
    s.adjustStart(2, 2.25);
    s.transformPiece(1, 4, 0);
    s.toggleRun();
    s.advance(2.0);
    expect(s.mode == Mode::Paused && hasPose(s, 1, 2, 4, 2, 0) &&
           hasPose(s, 2, 2.25, 4.25, 1, 0), "long carton ahead by its edge stops both at two seconds");

    s.reset();
    s.transformPiece(1, 0, 6);
    s.toggleRun();
    s.advance(2.0);
    expect(s.mode == Mode::Running && hasPose(s, 1, 2, 4, 2, 90) &&
           hasPose(s, 2, 2.25, 4.25, 1, 0), "same centers, turned carton leaves the belt running");
    s.advance(0.35);
    expect(s.mode == Mode::Paused && hasPose(s, 1, 2, 4.35, 2, 90) &&
           hasPose(s, 2, 2.25, 4.6, 1, 0), "cylinder is the first to touch after the carton turns");
}
}  // namespace

int main() {
    testTwoCartonRuns();
    testEditRules();
    testObliqueExtents();
    testTransformedPicking();
    testPickingAcrossMotion();
    testLeaderChangesAfterRotation();
    std::cout << "Step 4: " << checks - failures << '/' << checks << " checks passed\n";
    return failures == 0 ? 0 : 1;
}
