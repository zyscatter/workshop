#include "../scene.h"

#include <cmath>
#include <initializer_list>
#include <iostream>
#include <string>

namespace {
using workshop::Mode;
using workshop::PieceId;
using workshop::Shape;
using workshop::Simulation;

constexpr Shape carton = Shape::Carton, cylinder = Shape::Cylinder;
int checks = 0, failures = 0;

void expect(bool condition, const std::string& label) {
    ++checks;
    if (!condition) {
        ++failures;
        std::cerr << "FAIL " << label << '\n';
    }
}

struct ExpectedPiece {
    PieceId id;
    Shape shape;
    double start, current;
};

bool matches(const Simulation& s, ExpectedPiece expected) {
    const auto* item = s.findPiece(expected.id);
    return item && item->id == expected.id && item->shape == expected.shape &&
           std::abs(item->startX - expected.start) < 1e-10 &&
           std::abs(item->currentX - expected.current) < 1e-10;
}

void expectScene(const Simulation& s, Mode mode, std::initializer_list<ExpectedPiece> pieces,
                 const char* label) {
    bool valid = s.mode == mode && s.pieces.size() == pieces.size();
    for (auto piece : pieces) valid = matches(s, piece) && valid;
    expect(valid, label);
    if (!valid) {
        for (const auto& item : s.pieces) {
            std::cerr << "  #" << item.id << " start=" << item.startX
                      << " current=" << item.currentX << '\n';
        }
    }
}

// 三件的起点固定为 -2、0、2；分别加上独立预期的同一段位移。
void expectThree(const Simulation& s, Mode mode, double distance, const char* label) {
    expectScene(s, mode, {{1, carton, -2, -2 + distance}, {2, cylinder, 0, distance},
                          {3, carton, 2, 2 + distance}}, label);
}

void testThreeOnBelt() {
    Simulation s;
    expectScene(s, Mode::Editing, {{1, carton, -3.5, -3.5}, {2, cylinder, 0, 0}}, "defaults");
    expect(s.addPiece(carton) == 3, "second carton gets id 3");
    expectScene(s, Mode::Editing, {{1, carton, -3.5, -3.5}, {2, cylinder, 0, 0},
                                   {3, carton, -4.5, -4.5}}, "new carton fits at left edge");
    s.adjustStart(1, 1.5);
    s.adjustStart(3, 6.5);
    expectThree(s, Mode::Editing, 0, "two cartons edited independently");
    s.toggleRun();
    s.advance(0.75);
    expect(!s.addPiece(cylinder), "no add while running");
    expect(!s.removePiece(2), "no removal while running");
    s.adjustStart(1, 3.0);
    expectThree(s, Mode::Running, 0.75, "three move together and starts stay locked");
    s.toggleRun();
    s.advance(5.0);
    expect(!s.addPiece(carton), "no add while paused");
    expect(!s.removePiece(3), "no removal while paused");
    s.adjustStart(3, -1.0);
    expectThree(s, Mode::Paused, 0.75, "five seconds of pause; starts still locked");
    s.toggleRun();
    s.advance(0.25);
    expectThree(s, Mode::Running, 1.0, "resume each current position");
    s.advance(1.499999);
    expectThree(s, Mode::Running, 2.499999, "three still moving just before edge");
    s.advance(0.000001);
    expectThree(s, Mode::Paused, 2.5, "all stop at 0.50, 2.50, 4.50");
    s.toggleRun();
    s.advance(8.0);
    expectThree(s, Mode::Paused, 2.5, "space at the edge holds all three");
    s.reset();
    expectThree(s, Mode::Editing, 0, "R restores all three starts");
    expect(s.addPiece(cylinder) == 4, "rejected edits consumed no id");
}

void testPickingAndRemoval() {
    Simulation s;
    s.addPiece(carton);
    s.adjustStart(1, 1.5);
    s.adjustStart(3, 6.5);
    // 固定 960×480 视图，三个工件的中心沿传送带依次在 -2、0、2。
    expect(workshop::pickWorkpiece(960, 480, 313, 132, s) == 1, "pick left carton by id");
    expect(workshop::pickWorkpiece(960, 480, 500, 173, s) == 2, "pick middle cylinder by id");
    expect(workshop::pickWorkpiece(960, 480, 603, 202, s) == 3, "pick other carton by id");
    expect(s.removePiece(2), "delete middle id");
    expectScene(s, Mode::Editing, {{1, carton, -2, -2}, {3, carton, 2, 2}}, "survivors keep ids");
    expect(!workshop::pickWorkpiece(960, 480, 500, 173, s), "deleted middle pixel is empty");
    expect(s.removePiece(1), "delete first id");
    expect(!s.findPiece(1) && !s.findPiece(2), "deleted ids no longer resolve");
    expect(workshop::pickWorkpiece(960, 480, 603, 202, s) == 3, "remaining carton retains pick id");
    expect(!workshop::pickWorkpiece(960, 480, 313, 132, s), "deleted carton pixel is empty");
    expect(!s.removePiece(1), "deleting same id twice fails");
    s.adjustStart(1, 0.25);
    expectScene(s, Mode::Editing, {{3, carton, 2, 2}}, "stale id cannot edit surviving carton");
    s.toggleRun();
    s.advance(100.0);
    expectScene(s, Mode::Paused, {{3, carton, 2, 4.5}}, "single remaining piece runs alone");
    s.reset();
    expectScene(s, Mode::Editing, {{3, carton, 2, 2}}, "single remaining piece resets");
    expect(s.removePiece(3), "delete last id");
    s.toggleRun();
    s.advance(10.0);
    expectScene(s, Mode::Editing, {}, "space on an empty belt stays in edit mode");
    expect(!workshop::pickWorkpiece(960, 480, 603, 202, s), "empty belt has no pickable pieces");
    expect(s.addPiece(cylinder) == 4, "after clear, next id is four");
    expect(s.addPiece(cylinder) == 5, "two cylinders receive distinct ids");
    s.adjustStart(4, 2.0);
    expectScene(s, Mode::Editing, {{4, cylinder, -2.6, -2.6}, {5, cylinder, -3.8, -3.8}},
                "edit first cylinder without changing second");
}

void testSameShapePicking() {
    Simulation boxes;
    boxes.removePiece(2);
    boxes.addPiece(carton);
    boxes.adjustStart(1, 3.5);
    boxes.adjustStart(3, 5.0);  // #1 在 0，#3 在 0.50，投影部分重叠。
    expect(workshop::pickWorkpiece(960, 480, 451, 161, boxes) == 1, "exposed first carton");
    expect(workshop::pickWorkpiece(960, 480, 545, 183, boxes) == 3, "exposed second carton");
    expect(workshop::pickWorkpiece(960, 480, 516, 177, boxes) == 3, "closer face of second carton");
    expect(workshop::pickWorkpiece(960, 480, 487, 170, boxes) == 1, "coplanar faces keep first carton");
    boxes.adjustStart(3, -0.5);
    expect(workshop::pickWorkpiece(960, 480, 480, 165, boxes) == 1, "coincident cartons keep first id");
    boxes.removePiece(1);
    expect(workshop::pickWorkpiece(960, 480, 480, 165, boxes) == 3, "deletion reveals other carton id");

    Simulation cylinders;
    cylinders.removePiece(1);
    cylinders.addPiece(cylinder);
    cylinders.adjustStart(3, 5.1);  // #2 在 0，#3 从最左端 -4.60 移至 0.50。
    expect(workshop::pickWorkpiece(960, 480, 499, 175, cylinders) == 3, "closer second cylinder wall");
    expect(workshop::pickWorkpiece(960, 480, 498, 127, cylinders) == 2, "coplanar caps keep first cylinder");
}

void testPlacementGaps() {
    Simulation s;
    s.adjustStart(1, -1.0);  // 纸箱占 [-5,-4]。
    s.adjustStart(2, -4.5);  // 圆柱完全落在纸箱的占用区间内。
    expect(s.addPiece(carton) == 3 && matches(s, {3, carton, -3.5, -3.5}),
           "nested occupied intervals leave no phantom gap");
    s.removePiece(3);
    s.adjustStart(2, 0.3);   // 两件重叠后合起来占 [-5,-3.8]。
    expect(s.addPiece(cylinder) == 4 && matches(s, {4, cylinder, -3.4, -3.4}),
           "place after the union of overlapping pieces");

    Simulation gap;
    gap.adjustStart(1, 0.7);   // 纸箱占 [-3.3,-2.3]。
    gap.adjustStart(2, -4.5);  // 圆柱占 [-4.9,-4.1]；内部空档恰好为 0.8。
    expect(gap.addPiece(cylinder) == 3 && matches(gap, {3, cylinder, -3.7, -3.7}),
           "tangent placement fits exactly in a non-grid gap");
    gap.removePiece(3);
    gap.adjustStart(1, -0.0001);
    expect(gap.addPiece(cylinder) == 4 && matches(gap, {4, cylinder, -1.9001, -1.9001}),
           "gap short by 0.0001 is skipped in favor of next fit");
}

void testFullBelt(Shape shape, int capacity, double width) {
    Simulation s;
    s.removePiece(1);
    s.removePiece(2);
    const std::string prefix = shape == carton ? "packed cartons: " : "packed cylinders: ";
    // 十个纸箱正好占满；十二个圆柱之后只剩 0.4，两种工件都放不下。
    for (int i = 0; i < capacity; ++i) {
        const PieceId id = 3 + i;
        const double center = -5 + (i + 0.5) * width;
        expect(s.addPiece(shape) == id && matches(s, {id, shape, center, center}),
               prefix + "fill slot " + std::to_string(i + 1));
    }
    expect(!s.addPiece(carton), prefix + "reject carton when full");
    expect(!s.addPiece(cylinder), prefix + "reject cylinder when full");
    bool intact = s.pieces.size() == static_cast<std::size_t>(capacity);
    for (int i = 0; i < capacity; ++i) {
        const double center = -5 + (i + 0.5) * width;
        intact = matches(s, {static_cast<PieceId>(3 + i), shape, center, center}) && intact;
    }
    expect(intact, prefix + "failed adds preserve every existing id and position");
    expect(s.removePiece(7), prefix + "free fifth slot");
    const PieceId nextId = 3 + capacity;
    const double center = -5 + 4.5 * width;
    expect(s.addPiece(shape) == nextId && matches(s, {nextId, shape, center, center}),
           prefix + "reuse freed space with next unused id");
}
void testRerunAfterDeletion() {
    Simulation s;
    s.adjustStart(1, 1.5);
    s.addPiece(carton);
    s.adjustStart(3, 6.5);
    s.toggleRun();
    s.advance(3.0);
    expectThree(s, Mode::Paused, 2.5, "first run stops with carton 3 at the edge");
    s.reset();
    Simulation withoutLeader = s;  // 从同一份复位后的布局，分别删除尾件和领头件。

    s.removePiece(1);
    expectScene(s, Mode::Editing, {{2, cylinder, 0, 0}, {3, carton, 2, 2}},
                "delete only carton 1 after first run; survivors retain starts");
    s.toggleRun();
    s.advance(3.0);
    expectScene(s, Mode::Paused, {{2, cylinder, 0, 2.5}, {3, carton, 2, 4.5}},
                "carton 3 still leads on second run");
    s.reset();
    expectScene(s, Mode::Editing, {{2, cylinder, 0, 0}, {3, carton, 2, 2}},
                "second R restores surviving cylinder and carton");

    s.removePiece(2);
    s.removePiece(3);
    s.toggleRun();
    expectScene(s, Mode::Editing, {}, "space after clearing second run stays editable");
    expect(s.addPiece(carton) == 4 && matches(s, {4, carton, -4.5, -4.5}),
           "fresh carton after both runs gets next id and leftmost start");
    s.adjustStart(4, 0.25);
    expectScene(s, Mode::Editing, {{4, carton, -4.25, -4.25}}, "new carton can be edited");
    s.toggleRun();
    s.advance(0.5);
    expectScene(s, Mode::Running, {{4, carton, -4.25, -3.75}}, "new carton runs from edited start");

    withoutLeader.removePiece(3);
    withoutLeader.toggleRun();
    withoutLeader.advance(2.5);
    expectScene(withoutLeader, Mode::Running, {{1, carton, -2, 0.5}, {2, cylinder, 0, 2.5}},
                "removing the old leader lets the belt pass its former stopping distance");
    withoutLeader.advance(3.0);
    expectScene(withoutLeader, Mode::Paused, {{1, carton, -2, 2.6}, {2, cylinder, 0, 4.6}},
                "remaining cylinder determines the new stop");
}
}  // namespace

int main() {
    testThreeOnBelt();
    testPickingAndRemoval();
    testSameShapePicking();
    testPlacementGaps();
    testFullBelt(carton, 10, 1.0);
    testFullBelt(cylinder, 12, 0.8);
    testRerunAfterDeletion();
    std::cout << "Step 3: " << checks - failures << '/' << checks << " checks passed\n";
    return failures == 0 ? 0 : 1;
}
