#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <GL/gl.h>

#include <algorithm>
#include <chrono>
#include <cwchar>
#include <optional>
#include <string>

#include "scene.h"
#include "simulation.h"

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

workshop::Simulation simulation;
std::optional<PieceId> selected;
enum class EditNotice { None, BeltFull, OutsideBelt };
EditNotice editNotice = EditNotice::None;
Clock::time_point lastTick;
int dpi = 96;

struct WindowParts {
    HWND view{}, title{}, state{}, hint{}, positions{};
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

void refreshDisplay() {
    const auto* active = selected ? simulation.findPiece(*selected) : nullptr;
    const wchar_t* state;
    const wchar_t* hint;
    if (simulation.mode == Mode::Editing) {
        state = L"编辑中";
        if (editNotice == EditNotice::BeltFull) state = L"带面空间不足，无法添加";
        if (editNotice == EditNotice::OutsideBelt) state = L"超出带端，无法变形";
        if (simulation.pieces.empty()) {
            hint = L"1  添加纸箱      2  添加圆柱";
        } else if (active) {
            hint = L"← → 移动    ↑ ↓ 长度    Q / E 旋转    1 纸箱    2 圆柱    Delete 删除    空格 运行";
        } else {
            hint = L"单击工件选中      1  添加纸箱      2  添加圆柱      空格  运行";
        }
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
        const wchar_t* name = active->shape == Shape::Carton ? L"纸箱" : L"圆柱";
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
    if (!target || client.right <= 0 || client.bottom <= 0) return;
    HDC memory = CreateCompatibleDC(target);
    if (!memory) return;

    BITMAPINFO image{};
    image.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    image.bmiHeader.biWidth = client.right;
    image.bmiHeader.biHeight = client.bottom;
    image.bmiHeader.biPlanes = 1;
    image.bmiHeader.biBitCount = 32;
    image.bmiHeader.biCompression = BI_RGB;
    void* pixels = nullptr;
    HBITMAP bitmap = CreateDIBSection(memory, &image, DIB_RGB_COLORS, &pixels, nullptr, 0);
    if (bitmap) {
        HGDIOBJ previous = SelectObject(memory, bitmap);
        PIXELFORMATDESCRIPTOR format{};
        format.nSize = sizeof(format);
        format.nVersion = 1;
        format.dwFlags = PFD_DRAW_TO_BITMAP | PFD_SUPPORT_OPENGL | PFD_SUPPORT_GDI;
        format.iPixelType = PFD_TYPE_RGBA;
        format.cColorBits = 32;
        format.cDepthBits = 24;
        const int index = ChoosePixelFormat(memory, &format);
        if (index && SetPixelFormat(memory, index, &format)) {
            HGLRC context = wglCreateContext(memory);
            if (context) {
                HDC oldDC = wglGetCurrentDC();
                HGLRC oldContext = wglGetCurrentContext();
                if (wglMakeCurrent(memory, context)) {
                    workshop::drawScene(client.right, client.bottom, simulation, selected);
                    glFinish();
                    BitBlt(target, 0, 0, client.right, client.bottom, memory, 0, 0, SRCCOPY);
                }
                wglMakeCurrent(oldDC, oldContext);
                wglDeleteContext(context);
            }
        }
        SelectObject(memory, previous);
        DeleteObject(bitmap);
    }
    DeleteDC(memory);
}

void layout(HWND window) {
    RECT area{};
    GetClientRect(window, &area);
    const int width = area.right;
    const int header = px(62), footer = px(70), margin = px(24);
    const int viewHeight = std::max(1, static_cast<int>(area.bottom) - header - footer);
    MoveWindow(ui.title, margin, 0, px(210), header, TRUE);
    MoveWindow(ui.state, width - margin - px(240), 0, px(240), header, TRUE);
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

void handleKey(WPARAM key, bool repeated) {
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
            const auto added = simulation.addPiece(addCarton ? Shape::Carton : Shape::Cylinder);
            if (added) selected = added;
            else nextNotice = EditNotice::BeltFull;
        }
    }
    editNotice = nextNotice;
    refreshDisplay();
}

LRESULT CALLBACK viewportProc(HWND view, UINT message, WPARAM wParam, LPARAM lParam) {
    RECT client{};
    switch (message) {
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        BeginPaint(view, &paint);
        GetClientRect(view, &client);
        if (ui.context && client.right > 0 && client.bottom > 0) {
            workshop::drawScene(client.right, client.bottom, simulation, selected);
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
    case WM_LBUTTONDOWN:
        SetFocus(GetParent(view));
        GetClientRect(view, &client);
        editNotice = EditNotice::None;
        selected = workshop::pickWorkpiece(client.right, client.bottom,
                                           GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam), simulation);
        refreshDisplay();
        return 0;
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
    ui.state = makeLabel(window, SS_RIGHT, ui.stateFont);
    ui.hint = makeLabel(window, SS_LEFT, ui.textFont);
    ui.positions = makeLabel(window, SS_LEFT, ui.stateFont);
    if (!ui.title || !ui.state || !ui.hint || !ui.positions) return false;
    lastTick = Clock::now();
    if (!SetTimer(window, animationTimer, 16, nullptr)) return false;
    layout(window);
    refreshDisplay();
    return true;
}

LRESULT CALLBACK windowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_CREATE:
        return createControls(window) ? 0 : -1;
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
    HWND window = CreateWindowExW(0, mainClass, L"车间模拟 · 第四步",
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
