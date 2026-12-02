#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <commdlg.h>
#include <GL/gl.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cwchar>
#include <filesystem>
#include <iterator>
#include <optional>
#include <string>

#include "architecture.h"
#include "obj.h"
#include "scene.h"
#include "simulation.h"
#include "viewport_bmp.h"

namespace {
using Clock = std::chrono::steady_clock;
using workshop::Mode;
using workshop::PieceId;
using workshop::Shape;
using workshop::TransformResult;
using workshop::editStep;

constexpr wchar_t mainClass[] = L"WorkshopWindow";
constexpr wchar_t sceneClass[] = L"WorkshopViewport";
constexpr UINT_PTR animationTimer = 1;
constexpr COLORREF paper = RGB(248, 249, 246);
constexpr COLORREF ink = RGB(28, 46, 47);
constexpr COLORREF accent = RGB(16, 98, 89);

struct PrimitiveChoice { Shape shape; const wchar_t* name; };
constexpr PrimitiveChoice primitiveChoices[] = {
    {Shape::Cube, L"立方体"}, {Shape::Sphere, L"球"}, {Shape::Cylinder, L"圆柱"},
    {Shape::Cone, L"圆锥"}, {Shape::HexPrism, L"六棱柱"}, {Shape::HexFrustum, L"六棱台"},
};
constexpr UINT firstShapeCommand = 100;
constexpr UINT importCommand = 110, exportCommand = 111;
enum ViewCommand : UINT {
    LightLeft = 120, LightRight, LightXMinus, LightXPlus, LightYMinus, LightYPlus,
    LightZMinus, LightZPlus, LightDimmer, LightBrighter, LightReset, LightReadout,
    ChooseBaseColor = 140, DefaultBaseColor, FinishMatte, FinishGlossy,
    PatternNone, PatternStripes, PatternChecker, FewerRepeats, MoreRepeats, RepeatReadout,
    SavePicture = 160, OpenDoor = 170, CloseDoor
};

workshop::Simulation simulation;
workshop::WorkshopWall wall;
workshop::Camera camera;
workshop::Light light;
std::optional<PieceId> selected;
enum class CameraDrag { None, Orbit, Pan };
CameraDrag cameraDrag = CameraDrag::None;
POINT lastDragPoint{};
enum class EditNotice { None, BeltFull, OutsideBelt, FileError, Imported, Exported };
EditNotice editNotice = EditNotice::None;
std::wstring fileMessage;
Clock::time_point lastTick;
int dpi = 96;

struct WindowParts {
    HWND view{}, title{}, cameraHint{}, state{}, hint{}, positions{};
    HFONT titleFont{}, stateFont{}, textFont{};
    HBRUSH background{};
    HDC dc{};
    HGLRC context{};
    std::wstring previousState, previousHint, previousPositions;
} ui;

int px(int logical) {
    return MulDiv(logical, dpi, 96);
}

HFONT makeFont(int height, int weight) {
    return CreateFontW(-px(height), 0, 0, 0, weight, FALSE, FALSE, FALSE,
                       DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                       CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
}

HWND makeLabel(HWND parent, DWORD alignment, HFONT font, const wchar_t* text = L"") {
    HWND label = CreateWindowExW(0, L"STATIC", text,
        WS_VISIBLE | WS_CHILD | SS_CENTERIMAGE | SS_NOPREFIX | alignment,
        0, 0, 0, 0, parent, nullptr, GetModuleHandleW(nullptr), nullptr);
    SendMessageW(label, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
    return label;
}

void setLabel(HWND label, std::wstring& previous, const wchar_t* value) {
    if (previous != value) {
        SetWindowTextW(label, value);
        previous = value;
    }
}

const wchar_t* shapeName(Shape shape) {
    if (shape == Shape::Carton) return L"纸箱";
    for (const auto& choice : primitiveChoices) {
        if (shape == choice.shape) return choice.name;
    }
    return L"导入模型";
}

void refreshDisplay() {
    const auto* active = selected ? simulation.findPiece(*selected) : nullptr;
    const wchar_t* state;
    const wchar_t* hint;
    if (simulation.mode == Mode::Editing) {
        state = L"编辑中";
        if (editNotice == EditNotice::BeltFull) state = L"带面空间不足，无法添加";
        if (editNotice == EditNotice::OutsideBelt) state = L"超出带端，无法变形";
        if (editNotice == EditNotice::FileError) state = L"OBJ 操作失败";
        if (editNotice == EditNotice::Imported) state = L"已导入 OBJ";
        if (editNotice == EditNotice::Exported) state = L"已导出 OBJ";
        if (simulation.pieces.empty()) {
            hint = L"1  添加纸箱      2  添加圆柱";
        } else if (active) {
            hint = L"← → 移动    ↑ ↓ 长度    Q / E 旋转    1 纸箱    2 圆柱    Delete 删除    空格 运行";
        } else {
            hint = L"单击工件选中      1  添加纸箱      2  添加圆柱      空格  运行";
        }
        if (editNotice == EditNotice::FileError) hint = fileMessage.c_str();
    } else if (simulation.mode == Mode::Running) {
        state = L"运行中";
        hint = L"空格  暂停      R  回到起点";
    } else if (simulation.atEnd()) {
        state = L"已到末端";
        hint = L"R  回到起点，重新摆放";
    } else {
        state = L"已暂停";
        hint = L"空格  继续      R  回到起点";
    }
    const wchar_t* positionText = simulation.pieces.empty() ? L"传送带为空" : L"未选中工件";
    wchar_t positions[96];
    if (active) {
        const wchar_t* name = shapeName(active->shape);
        std::swprintf(positions, 96, L"%ls #%u     起点  %.2f     当前位置  %.2f     角度  %d°     长度  %.2f×",
                      name, active->id, active->startX, active->currentX,
                      active->angleDegrees, active->lengthScale);
        positionText = positions;
    }
    setLabel(ui.state, ui.previousState, state);
    setLabel(ui.hint, ui.previousHint, hint);
    setLabel(ui.positions, ui.previousPositions, positionText);
    InvalidateRect(ui.view, nullptr, FALSE);
}

HMENU appendPopup(HMENU bar, const wchar_t* title) {
    HMENU popup = CreatePopupMenu();
    if (popup && !AppendMenuW(bar, MF_POPUP, reinterpret_cast<UINT_PTR>(popup), title)) {
        DestroyMenu(popup);
        return nullptr;
    }
    return popup;
}

bool installMenus(HWND window) {
    HMENU bar = CreateMenu();
    if (!bar) return false;
    HMENU add = appendPopup(bar, L"添加工件(&A)");
    HMENU file = appendPopup(bar, L"模型文件(&M)");
    HMENU lighting = appendPopup(bar, L"灯光(&L)");
    HMENU appearance = appendPopup(bar, L"工件外观(&P)");
    HMENU workshopMenu = appendPopup(bar, L"车间(&W)");
    bool ok = add && file && lighting && appearance && workshopMenu;
    for (UINT i = 0; ok && i < std::size(primitiveChoices); ++i) {
        ok = AppendMenuW(add, MF_STRING, firstShapeCommand + i, primitiveChoices[i].name);
    }
    struct Entry { UINT id; const wchar_t* title; };
    constexpr Entry lights[] = {
        {LightReadout, L"灯位与亮度"}, {LightLeft, L"灯移到左侧"}, {LightRight, L"灯移到右侧"},
        {LightXMinus, L"X 减少 1"}, {LightXPlus, L"X 增加 1"}, {LightYMinus, L"Y 降低 1"},
        {LightYPlus, L"Y 升高 1"}, {LightZMinus, L"Z 减少 1"}, {LightZPlus, L"Z 增加 1"},
        {LightDimmer, L"亮度降低 25%"}, {LightBrighter, L"亮度提高 25%"}, {LightReset, L"恢复默认灯光"}
    };
    constexpr Entry finishes[] = {
        {ChooseBaseColor, L"选择底色…"}, {DefaultBaseColor, L"恢复工件原色"},
        {FinishMatte, L"哑光"}, {FinishGlossy, L"亮面"}, {PatternNone, L"无贴图"},
        {PatternStripes, L"条纹"}, {PatternChecker, L"棋盘格"}, {RepeatReadout, L"图案密度"},
        {FewerRepeats, L"图案变疏"}, {MoreRepeats, L"图案变密"}
    };
    for (const auto& entry : lights) ok = ok && AppendMenuW(lighting, MF_STRING, entry.id, entry.title);
    for (const auto& entry : finishes) ok = ok && AppendMenuW(appearance, MF_STRING, entry.id, entry.title);
    if (ok && AppendMenuW(workshopMenu, MF_STRING, OpenDoor, L"开门") &&
        AppendMenuW(workshopMenu, MF_STRING, CloseDoor, L"关门") &&
        AppendMenuW(bar, MF_STRING, SavePicture, L"保存画面(&S)…") &&
        AppendMenuW(file, MF_STRING, importCommand, L"导入 OBJ…") &&
        AppendMenuW(file, MF_STRING, exportCommand, L"导出选中工件…") && SetMenu(window, bar)) {
        return true;
    }
    DestroyMenu(bar);
    return false;
}

void updateMenus(HMENU bar) {
    CheckMenuRadioItem(GetSubMenu(bar, 4), OpenDoor, CloseDoor,
                       wall.door == workshop::DoorState::Open ? OpenDoor : CloseDoor, MF_BYCOMMAND);
    const bool editing = simulation.mode == Mode::Editing;
    for (UINT i = 0; i < std::size(primitiveChoices); ++i) {
        EnableMenuItem(GetSubMenu(bar, 0), firstShapeCommand + i, editing ? MF_ENABLED : MF_GRAYED);
    }
    HMENU file = GetSubMenu(bar, 1);
    EnableMenuItem(file, importCommand, editing ? MF_ENABLED : MF_GRAYED);
    EnableMenuItem(file, exportCommand, editing && selected ? MF_ENABLED : MF_GRAYED);
    HMENU lighting = GetSubMenu(bar, 2);
    wchar_t readout[96]{};
    std::swprintf(readout, std::size(readout), L"灯位 (%g, %g, %g)　亮度 %.0f%%",
                  light.position[0], light.position[1], light.position[2], light.intensity * 100);
    ModifyMenuW(lighting, LightReadout, MF_BYCOMMAND | MF_STRING | MF_GRAYED, LightReadout, readout);
    EnableMenuItem(lighting, LightDimmer, light.intensity <= 0 ? MF_GRAYED : MF_ENABLED);
    EnableMenuItem(lighting, LightBrighter, light.intensity >= 2 ? MF_GRAYED : MF_ENABLED);

    const auto* piece = selected ? simulation.findPiece(*selected) : nullptr;
    HMENU appearance = GetSubMenu(bar, 3);
    for (UINT id = ChooseBaseColor; id <= MoreRepeats; ++id) {
        EnableMenuItem(appearance, id, piece ? MF_ENABLED : MF_GRAYED);
        CheckMenuItem(appearance, id, MF_UNCHECKED);
    }
    if (piece) {
        const auto& a = piece->appearance;
        CheckMenuRadioItem(appearance, FinishMatte, FinishGlossy,
                           a.finish == workshop::Finish::Glossy ? FinishGlossy : FinishMatte, MF_BYCOMMAND);
        UINT pattern = a.pattern == workshop::Pattern::Stripes ? PatternStripes :
                       a.pattern == workshop::Pattern::Checker ? PatternChecker : PatternNone;
        CheckMenuRadioItem(appearance, PatternNone, PatternChecker, pattern, MF_BYCOMMAND);
        EnableMenuItem(appearance, FewerRepeats, a.repeats <= 1 ? MF_GRAYED : MF_ENABLED);
        EnableMenuItem(appearance, MoreRepeats, a.repeats >= 12 ? MF_GRAYED : MF_ENABLED);
        std::swprintf(readout, std::size(readout), L"图案密度　%d", a.repeats);
    }
    ModifyMenuW(appearance, RepeatReadout, MF_BYCOMMAND | MF_GRAYED | MF_STRING, RepeatReadout,
                piece ? readout : L"请先单击工件");
}

void changeLight(UINT command) {
    if (command == LightLeft || command == LightRight) {
        light.position[0] = command == LightLeft ? -4.0 : 4.0;
    } else if (command >= LightXMinus && command <= LightZPlus) {
        const auto offset = command - LightXMinus;
        light.position[offset / 2] += offset % 2 ? 1.0 : -1.0;
    } else if (command == LightDimmer || command == LightBrighter) {
        light.intensity = std::clamp(light.intensity + (command == LightBrighter ? .25 : -.25), 0.0, 2.0);
    } else if (command == LightReset) {
        light = workshop::Light{};
    }
    refreshDisplay();
}

void changeAppearance(HWND window, UINT command) {
    const auto* piece = selected ? simulation.findPiece(*selected) : nullptr;
    if (!piece) return;
    const auto id = piece->id;
    auto appearance = piece->appearance;
    switch (command) {
    case ChooseBaseColor: {
        static COLORREF palette[16]{};
        const auto rgb = workshop::baseColor(*piece);
        CHOOSECOLORW chooser{};
        chooser.lStructSize = sizeof(chooser);
        chooser.hwndOwner = window;
        chooser.rgbResult = RGB(rgb[0], rgb[1], rgb[2]);
        chooser.lpCustColors = palette;
        chooser.Flags = CC_FULLOPEN | CC_RGBINIT;
        if (!ChooseColorW(&chooser)) return;
        appearance.color = std::array<unsigned char, 3>{
            GetRValue(chooser.rgbResult), GetGValue(chooser.rgbResult), GetBValue(chooser.rgbResult)};
        break;
    }
    case DefaultBaseColor: appearance.color.reset(); break;
    case FinishMatte: appearance.finish = workshop::Finish::Matte; break;
    case FinishGlossy: appearance.finish = workshop::Finish::Glossy; break;
    case PatternNone: appearance.pattern = workshop::Pattern::None; break;
    case PatternStripes: appearance.pattern = workshop::Pattern::Stripes; break;
    case PatternChecker: appearance.pattern = workshop::Pattern::Checker; break;
    case FewerRepeats: appearance.repeats = std::max(1, appearance.repeats - 1); break;
    case MoreRepeats: appearance.repeats = std::min(12, appearance.repeats + 1); break;
    default: return;
    }
    simulation.setAppearance(id, appearance);
    refreshDisplay();
}

// 从 build 目录找到项目自带的 OBJ 样例，双击程序和从 VS Code 启动都可用。
std::wstring modelDirectory() {
    std::array<wchar_t, 32768> path{};
    const DWORD size = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (!size || size >= path.size()) return {};
    auto folder = std::filesystem::path(path.data()).parent_path().parent_path() / L"assets" / L"models";
    std::error_code error;
    return std::filesystem::is_directory(folder, error) ? folder.wstring() : std::wstring{};
}

void showObjDialog(HWND window, bool exporting) {
    const auto* active = selected ? simulation.findPiece(*selected) : nullptr;
    if (exporting && !active) return;
    std::array<wchar_t, 32768> path{};
    if (exporting) std::swprintf(path.data(), path.size(), L"%ls.obj", shapeName(active->shape));
    const auto directory = modelDirectory();
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = window;
    dialog.lpstrTitle = exporting ? L"导出选中工件" : L"导入 OBJ";
    dialog.lpstrFilter = L"Wavefront OBJ (*.obj)\0*.obj\0所有文件 (*.*)\0*.*\0";
    dialog.lpstrDefExt = L"obj";
    dialog.lpstrFile = path.data();
    dialog.nMaxFile = static_cast<DWORD>(path.size());
    dialog.lpstrInitialDir = directory.empty() ? nullptr : directory.c_str();
    dialog.Flags = OFN_EXPLORER | OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY |
                   (exporting ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
    const BOOL accepted = exporting ? GetSaveFileNameW(&dialog) : GetOpenFileNameW(&dialog);
    if (!accepted) {
        if (CommDlgExtendedError() == 0) return;
        fileMessage = L"无法打开文件选择窗口，请重试。";
        editNotice = EditNotice::FileError;
    } else if (exporting) {
        editNotice = workshop::saveObj(path.data(), *active, fileMessage)
            ? EditNotice::Exported : EditNotice::FileError;
    } else {
        workshop::Mesh mesh;
        if (!workshop::loadObj(path.data(), mesh, fileMessage)) {
            editNotice = EditNotice::FileError;
        } else if (const auto added = simulation.addImported(std::move(mesh))) {
            selected = added;
            editNotice = EditNotice::Imported;
        } else {
            editNotice = EditNotice::BeltFull;
        }
    }
    refreshDisplay();
}

void addPrimitive(Shape shape) {
    const auto added = simulation.addPiece(shape);
    editNotice = added ? EditNotice::None : EditNotice::BeltFull;
    if (added) selected = added;
    refreshDisplay();
}

bool openGraphics(HWND view) {
    ui.dc = GetDC(view);
    if (!ui.dc) return false;
    PIXELFORMATDESCRIPTOR format{};
    format.nSize = sizeof(format);
    format.nVersion = 1;
    format.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    format.iPixelType = PFD_TYPE_RGBA;
    format.cColorBits = 24;
    format.cDepthBits = 24;
    format.iLayerType = PFD_MAIN_PLANE;
    const int index = ChoosePixelFormat(ui.dc, &format);
    if (!index || !SetPixelFormat(ui.dc, index, &format)) return false;
    ui.context = wglCreateContext(ui.dc);
    return ui.context && wglMakeCurrent(ui.dc, ui.context);
}

void closeGraphics(HWND view) {
    if (ui.context) {
        wglMakeCurrent(nullptr, nullptr);
        wglDeleteContext(ui.context);
        ui.context = nullptr;
    }
    if (ui.dc) {
        ReleaseDC(view, ui.dc);
        ui.dc = nullptr;
    }
}

// Windows 打印窗口到位图时，目标 HDC 与屏幕上的双缓冲窗口无关。
// 在同尺寸的 DIB 中用同一个 drawScene 重绘，桌面锁定或窗口被遮挡也能取到场景。
void printViewport(HWND view, HDC target) {
    RECT client{};
    GetClientRect(view, &client);
    workshop::ViewportImage image;
    std::wstring error;
    if (target && workshop::captureViewportImage(client.right, client.bottom, simulation, selected,
                                                 camera, light, image, error, &wall)) {
        workshop::paintViewportImage(target, image);
    }
}

void layout(HWND window) {
    RECT area{};
    GetClientRect(window, &area);
    const int width = area.right;
    const int header = px(62), footer = px(70), margin = px(24);
    const int viewHeight = std::max(1, static_cast<int>(area.bottom) - header - footer);
    const int helpLeft = margin + px(140);
    const int stateLeft = width - margin - px(180);
    MoveWindow(ui.title, margin, 0, px(140), header, TRUE);
    MoveWindow(ui.cameraHint, helpLeft, 0, std::max(1, stateLeft - helpLeft), header, TRUE);
    MoveWindow(ui.state, stateLeft, 0, px(180), header, TRUE);
    MoveWindow(ui.view, 0, header, width, viewHeight, TRUE);
    const int bottom = header + viewHeight;
    const int lineWidth = std::max(1, width - 2 * margin);
    MoveWindow(ui.positions, margin, bottom + px(5), lineWidth, px(29), TRUE);
    MoveWindow(ui.hint, margin, bottom + px(33), lineWidth, px(30), TRUE);
}

// 输入事件也结算到事件发生的时刻。每次恢复运行都从当下重新计时。
void advanceToNow() {
    const auto now = Clock::now();
    const double seconds = std::chrono::duration<double>(now - lastTick).count();
    lastTick = now;
    simulation.advance(seconds);
}

void savePicture(HWND window) {
    RECT size{};
    GetClientRect(ui.view, &size);
    workshop::ViewportImage frame;
    std::wstring error;
    if (size.right <= 0 || size.bottom <= 0 || !ui.context || !wglMakeCurrent(ui.dc, ui.context)) {
        MessageBoxW(window, L"当前三维视口不可用。", L"保存画面", MB_OK | MB_ICONERROR);
        return;
    }
    advanceToNow();
    workshop::drawScene(size.right, size.bottom, simulation, selected, camera, light, true, &wall);
    const bool captured = workshop::readViewportBackBuffer(size.right, size.bottom, frame, error);
    SwapBuffers(ui.dc);
    refreshDisplay();
    if (!captured) {
        MessageBoxW(window, error.c_str(), L"保存画面", MB_OK | MB_ICONERROR);
        return;
    }
    // Windows 的文件框会继续派发定时器消息；这里只保存弹框前读到的那一帧。
    wchar_t path[32768] = L"车间画面.bmp";
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = window;
    dialog.lpstrTitle = L"保存画面";
    dialog.lpstrFilter = L"Windows 位图 (*.bmp)\0*.bmp\0";
    dialog.lpstrDefExt = L"bmp";
    dialog.lpstrFile = path;
    dialog.nMaxFile = static_cast<DWORD>(std::size(path));
    dialog.Flags = OFN_EXPLORER | OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST | OFN_OVERWRITEPROMPT;
    if (!GetSaveFileNameW(&dialog)) {
        if (CommDlgExtendedError()) MessageBoxW(window, L"无法打开保存窗口。", L"保存画面", MB_OK | MB_ICONERROR);
        return;
    }
    if (!workshop::saveViewportBmp(path, frame, error)) {
        MessageBoxW(window, error.c_str(), L"保存画面", MB_OK | MB_ICONERROR);
    }
}

void handleKey(WPARAM key, bool repeated) {
    if (key == 'F') {
        if (!repeated) {
            RECT client{};
            GetClientRect(ui.view, &client);
            camera.fit(simulation, client.right, client.bottom, &wall);
            InvalidateRect(ui.view, nullptr, FALSE);
        }
        return;
    }
    EditNotice nextNotice = EditNotice::None;
    if (key == VK_SPACE && !repeated) {
        advanceToNow();
        simulation.toggleRun();
    } else if (key == 'R' && !repeated) {
        simulation.reset();
    } else {
        if (simulation.mode != Mode::Editing) return;
        if (selected && (key == VK_LEFT || key == VK_RIGHT)) {
            simulation.adjustStart(*selected, key == VK_RIGHT ? editStep : -editStep);
        } else if (selected && (key == VK_UP || key == VK_DOWN || key == 'Q' || key == 'E')) {
            int scaleSteps = 0, angleSteps = 0;
            switch (key) {
                case VK_UP:   scaleSteps = 1; break;
                case VK_DOWN: scaleSteps = -1; break;
                case 'Q':     angleSteps = -1; break;
                case 'E':     angleSteps = 1; break;
            }
            if (simulation.transformPiece(*selected, scaleSteps, angleSteps) == TransformResult::OutOfBounds) {
                nextNotice = EditNotice::OutsideBelt;
            }
        } else if (key == VK_DELETE && selected && !repeated) {
            if (simulation.removePiece(*selected)) selected.reset();
        } else {
            const bool addCarton = key == '1' || key == VK_NUMPAD1;
            const bool addCylinder = key == '2' || key == VK_NUMPAD2;
            if (repeated || (!addCarton && !addCylinder)) return;
            addPrimitive(addCarton ? Shape::Carton : Shape::Cylinder);
            return;
        }
    }
    editNotice = nextNotice;
    refreshDisplay();
}

// 鼠标滚轮的位置由 Windows 用屏幕坐标报告，拾取和缩放共用视图区坐标。
void zoomViewport(WPARAM wheel, LPARAM screenPoint) {
    POINT point{GET_X_LPARAM(screenPoint), GET_Y_LPARAM(screenPoint)};
    RECT client{};
    ScreenToClient(ui.view, &point);
    GetClientRect(ui.view, &client);
    if (!PtInRect(&client, point)) return;
    const double steps = static_cast<double>(GET_WHEEL_DELTA_WPARAM(wheel)) / WHEEL_DELTA;
    camera.zoomAt(steps, point.x, point.y, client.right, client.bottom);
    InvalidateRect(ui.view, nullptr, FALSE);
}

void endCameraDrag(HWND view) {
    cameraDrag = CameraDrag::None;
    if (GetCapture() == view) ReleaseCapture();
}

LRESULT CALLBACK viewportProc(HWND view, UINT message, WPARAM wParam, LPARAM lParam) {
    RECT client{};
    switch (message) {
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        BeginPaint(view, &paint);
        GetClientRect(view, &client);
        if (ui.context && client.right > 0 && client.bottom > 0) {
            workshop::drawScene(client.right, client.bottom, simulation, selected, camera, light, true, &wall);
            SwapBuffers(ui.dc);
        }
        EndPaint(view, &paint);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PRINT:
        if (!(lParam & PRF_CLIENT)) break;
        [[fallthrough]];
    case WM_PRINTCLIENT:
        printViewport(view, reinterpret_cast<HDC>(wParam));
        return 0;
    case WM_RBUTTONDOWN:
    case WM_MBUTTONDOWN:
        if (cameraDrag == CameraDrag::None) {
            SetFocus(GetParent(view));
            SetCapture(view);
            if (GetCapture() != view) return 0;
            cameraDrag = message == WM_RBUTTONDOWN ? CameraDrag::Orbit : CameraDrag::Pan;
            lastDragPoint = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        }
        return 0;
    case WM_MOUSEMOVE:
        if (cameraDrag != CameraDrag::None) {
            const POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            const int dx = point.x - lastDragPoint.x;
            const int dy = point.y - lastDragPoint.y;
            if (cameraDrag == CameraDrag::Orbit) {
                camera.orbit(dx, dy);
            } else {
                GetClientRect(view, &client);
                camera.pan(dx, dy, client.right, client.bottom);
            }
            lastDragPoint = point;
            InvalidateRect(view, nullptr, FALSE);
        }
        return 0;
    case WM_RBUTTONUP:
    case WM_MBUTTONUP:
        if ((message == WM_RBUTTONUP && cameraDrag == CameraDrag::Orbit) ||
            (message == WM_MBUTTONUP && cameraDrag == CameraDrag::Pan)) endCameraDrag(view);
        return 0;
    case WM_CANCELMODE:
        endCameraDrag(view);
        return 0;
    case WM_CAPTURECHANGED:
        cameraDrag = CameraDrag::None;
        return 0;
    case WM_LBUTTONDOWN:
        if (cameraDrag != CameraDrag::None) return 0;
        SetFocus(GetParent(view));
        GetClientRect(view, &client);
        editNotice = EditNotice::None;
        selected = workshop::pickWorkpiece(client.right, client.bottom,
                                           GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam), simulation, camera, &wall);
        refreshDisplay();
        return 0;
    case WM_MOUSEWHEEL:
    case WM_KEYDOWN:
        return SendMessageW(GetParent(view), message, wParam, lParam);
    case WM_DESTROY:
        closeGraphics(view);
        return 0;
    }
    return DefWindowProcW(view, message, wParam, lParam);
}

bool createControls(HWND window) {
    ui.view = CreateWindowExW(0, sceneClass, L"传送带场景",
        WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, 0, 0, 1, 1, window, nullptr,
        GetModuleHandleW(nullptr), nullptr);
    if (!ui.view || !openGraphics(ui.view)) return false;
    ui.titleFont = makeFont(23, FW_SEMIBOLD);
    ui.stateFont = makeFont(16, FW_SEMIBOLD);
    ui.textFont = makeFont(15, FW_NORMAL);
    ui.title = makeLabel(window, SS_LEFT, ui.titleFont, L"传送带车间");
    ui.cameraHint = makeLabel(window, SS_CENTER, ui.textFont, L"滚轮缩放　右拖环绕　中拖平移　F 全景");
    ui.state = makeLabel(window, SS_RIGHT, ui.stateFont);
    ui.hint = makeLabel(window, SS_LEFT, ui.textFont);
    ui.positions = makeLabel(window, SS_LEFT, ui.stateFont);
    if (!ui.title || !ui.cameraHint || !ui.state || !ui.hint || !ui.positions) return false;
    lastTick = Clock::now();
    if (!SetTimer(window, animationTimer, 16, nullptr)) return false;
    layout(window);
    refreshDisplay();
    return true;
}

LRESULT CALLBACK windowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_CREATE:
        return installMenus(window) && createControls(window) ? 0 : -1;
    case WM_INITMENU:
        if (reinterpret_cast<HMENU>(wParam) == GetMenu(window)) updateMenus(GetMenu(window));
        return 0;
    case WM_COMMAND: {
        const UINT id = LOWORD(wParam);
        if (id == SavePicture) { savePicture(window); return 0; }
        if (id == OpenDoor || id == CloseDoor) {
            wall.door = id == OpenDoor ? workshop::DoorState::Open : workshop::DoorState::Closed;
            refreshDisplay();
            return 0;
        }
        if (id >= LightLeft && id <= LightReset) { changeLight(id); return 0; }
        if (id >= ChooseBaseColor && id <= MoreRepeats) { changeAppearance(window, id); return 0; }
        if (simulation.mode != Mode::Editing) return 0;
        if (id >= firstShapeCommand && id < firstShapeCommand + std::size(primitiveChoices)) {
            addPrimitive(primitiveChoices[id - firstShapeCommand].shape);
        } else if (id == importCommand || id == exportCommand) {
            showObjDialog(window, id == exportCommand);
        }
        return 0;
    }
    case WM_SIZE:
        if (ui.positions && wParam != SIZE_MINIMIZED) layout(window);
        return 0;
    case WM_GETMINMAXINFO: {
        auto* limits = reinterpret_cast<MINMAXINFO*>(lParam);
        limits->ptMinTrackSize = {px(670), px(420)};
        return 0;
    }
    case WM_CTLCOLORSTATIC: {
        HDC dc = reinterpret_cast<HDC>(wParam);
        SetTextColor(dc, reinterpret_cast<HWND>(lParam) == ui.state ? accent : ink);
        SetBkColor(dc, paper);
        return reinterpret_cast<LRESULT>(ui.background);
    }
    case WM_KEYDOWN:
        handleKey(wParam, (lParam & (1L << 30)) != 0);
        return 0;
    case WM_MOUSEWHEEL:
        zoomViewport(wParam, lParam);
        return 0;
    case WM_ACTIVATEAPP:
        if (!wParam && cameraDrag != CameraDrag::None) endCameraDrag(ui.view);
        break;
    case WM_TIMER:
        if (wParam == animationTimer && simulation.mode == Mode::Running) {
            advanceToNow();
            refreshDisplay();
        }
        return 0;
    case WM_DESTROY:
        KillTimer(window, animationTimer);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}
}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    SetProcessDPIAware();
    HDC screen = GetDC(nullptr);
    dpi = GetDeviceCaps(screen, LOGPIXELSY);
    ReleaseDC(nullptr, screen);
    ui.background = CreateSolidBrush(paper);
    WNDCLASSW viewport{};
    viewport.style = CS_OWNDC | CS_HREDRAW | CS_VREDRAW;
    viewport.lpfnWndProc = viewportProc;
    viewport.hInstance = instance;
    viewport.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    viewport.lpszClassName = sceneClass;
    WNDCLASSW frame{};
    frame.lpfnWndProc = windowProc;
    frame.hInstance = instance;
    frame.hCursor = viewport.hCursor;
    frame.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    frame.hbrBackground = ui.background;
    frame.lpszClassName = mainClass;
    if (!RegisterClassW(&viewport) || !RegisterClassW(&frame)) return 1;

    RECT workArea{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &workArea, 0);
    const int width = std::min(px(1040), static_cast<int>(workArea.right - workArea.left));
    const int height = std::min(px(690), static_cast<int>(workArea.bottom - workArea.top));
    HWND window = CreateWindowExW(0, mainClass, L"车间模拟 · 第九步",
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        workArea.left + (workArea.right - workArea.left - width) / 2,
        workArea.top + (workArea.bottom - workArea.top - height) / 2,
        width, height, nullptr, nullptr, instance, nullptr);
    if (!window) {
        MessageBoxW(nullptr, L"无法创建演示窗口。请检查 Windows 的 OpenGL 显示支持。",
                    L"车间模拟", MB_OK | MB_ICONERROR);
        return 1;
    }
    ShowWindow(window, show);
    UpdateWindow(window);
    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    DeleteObject(ui.titleFont);
    DeleteObject(ui.stateFont);
    DeleteObject(ui.textFont);
    DeleteObject(ui.background);
    return static_cast<int>(message.wParam);
}
