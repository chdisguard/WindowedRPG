#include "GameWindow.h"
#include "World.h"

#include <algorithm>

namespace {
    void AddSilhouette(HRGN region, const Overhang& part) {
        const auto& runs = part.frame->silhouette;
        const int width = part.frame->image->GetWidth();
        const int height = part.frame->image->GetHeight();

        // Win32 принимает целый набор отсортированных полос одним вызовом.
        // Так мы не пересобираем сложный регион после каждой строки головы.
        const DWORD bytes = static_cast<DWORD>(sizeof(RGNDATAHEADER) + runs.size() * sizeof(RECT));
        std::vector<BYTE> buffer(bytes);
        auto* data = reinterpret_cast<RGNDATA*>(buffer.data());
        auto* rectangles = reinterpret_cast<RECT*>(data->Buffer);
        auto& header = data->rdh;
        header.dwSize = sizeof(RGNDATAHEADER);
        header.iType = RDH_RECTANGLES;
        header.rcBound = {part.x, part.y, part.x + part.size, part.y + part.size};
        for (const RECT& run : runs) {
            const int top = part.y + MulDiv(run.top, part.size, height);
            const int bottom = part.y + MulDiv(run.bottom, part.size, height);
            const int left = part.x + MulDiv(run.left, part.size, width);
            const int right = part.x + MulDiv(run.right, part.size, width);
            if (left < right && top < bottom) {
                rectangles[header.nCount++] = {left, top, right, bottom};
            }
        }
        if (header.nCount == 0) {
            return;
        }
        header.nRgnSize = header.nCount * sizeof(RECT);
        HRGN silhouette = ExtCreateRegion(nullptr, bytes, data);
        if (silhouette) {
            CombineRgn(region, region, silhouette, RGN_OR);
            DeleteObject(silhouette);
        }
    }
}

GameWindow::GameWindow(World& world, Floor floor, int scale, bool movable)
    : world(world), floor(std::move(floor)), scale(scale), movable(movable) {}

GameWindow::~GameWindow() {
    if (floorRegion) {
        DeleteObject(floorRegion);
    }
    if (handle) {
        DestroyWindow(handle);
    }
}

bool GameWindow::Create(HINSTANCE instance, int x, int y) {
    WNDCLASSW windowClass{};
    windowClass.hInstance = instance;
    windowClass.lpfnWndProc = WindowProc;
    windowClass.lpszClassName = L"RpgGameWindow";
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    if (!RegisterClassW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }

    if (!CreateWindowExW(0, windowClass.lpszClassName, L"Windowed RPG", WS_POPUP,
        x, y, Width() * scale, Height() * scale, nullptr, nullptr, instance, this)) {
        return false;
    }
    SetLayout(x, y, scale);
    return true;
}

void GameWindow::Show() {
    ShowWindow(handle, SW_SHOW);
}

void GameWindow::Move(int x, int y) {
    SetWindowPos(handle, nullptr, x - SideMargin(), y - TopMargin(), 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

void GameWindow::SetLayout(int x, int y, int newScale) {
    scale = newScale;
    previousParts.clear();
    // Оставляем над полом место для головы. Видимой будет только часть под силуэтом.
    SetWindowPos(handle, nullptr, x - SideMargin(), y - TopMargin(), Width() * scale + 2 * SideMargin(), Height() * scale + TopMargin(),
        SWP_NOZORDER | SWP_NOACTIVATE);
    if (floorRegion) {
        DeleteObject(floorRegion);
    }
    floorRegion = floor.CreateRegion(scale);
    HRGN region = CreateRectRgn(0, 0, 0, 0);
    CombineRgn(region, floorRegion, nullptr, RGN_COPY);
    OffsetRgn(region, SideMargin(), TopMargin());
    ApplyRegion(region);
}

void GameWindow::ApplyRegion(HRGN region) {
    // Последняя доска может быть короче тайла. Не показываем остаток на соседнем мониторе.
    if (world.archipelago && !floor.IsFerry()) {
        RECT clip = world.Screen(), bounds{};
        GetWindowRect(handle, &bounds);
        OffsetRect(&clip, -bounds.left, -bounds.top);
        HRGN visible = CreateRectRgnIndirect(&clip);
        CombineRgn(region, region, visible, RGN_AND);
        DeleteObject(visible);
    }
    // После успешного вызова Windows сама освободит регион.
    if (!SetWindowRgn(handle, region, TRUE)) {
        DeleteObject(region);
    }
}

void GameWindow::ReserveSpriteSpace(int top, int side) {
    // Габариты задаём при загрузке персонажей. При касании края меняется только маска.
    if (top <= margin && side <= sideMargin) {
        return;
    }
    const RECT bounds = Bounds();
    margin = std::max(margin, top);
    sideMargin = std::max(sideMargin, side);
    SetLayout(bounds.left, bounds.top, scale);
}

void GameWindow::UpdateShape(const std::vector<Overhang>& parts) {
    // Для обычного кадра достаточно запланировать отрисовку, форма уже верна.
    if (parts == previousParts) {
        Redraw();
        return;
    }
    // Контур острова уже готов. К его копии добавляем только выступающие силуэты.
    HRGN region = CreateRectRgn(0, 0, 0, 0);
    CombineRgn(region, floorRegion, nullptr, RGN_COPY);
    for (const auto& part : parts) {
        AddSilhouette(region, part);
    }
    OffsetRgn(region, SideMargin(), TopMargin());
    ApplyRegion(region);
    previousParts = parts;
    // Сразу заполняем открывшиеся пиксели из двойного буфера.
    RedrawWindow(handle, nullptr, nullptr, RDW_INVALIDATE | RDW_NOERASE | RDW_UPDATENOW);
}

void GameWindow::Redraw() const {
    if (handle) {
        InvalidateRect(handle, nullptr, FALSE);
    }
}

RECT GameWindow::Bounds() const {
    RECT rectangle{};
    GetWindowRect(handle, &rectangle);
    // Якоря сцены, стыки и движение всегда считаем от начала пола.
    rectangle.left += SideMargin();
    rectangle.right -= SideMargin();
    rectangle.top += TopMargin();
    return rectangle;
}

LRESULT CALLBACK GameWindow::WindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    // Win32 вызывает одну функцию для всех окон. Здесь привязываем к HWND наш объект C++.
    if (message == WM_NCCREATE) {
        auto* window = static_cast<GameWindow*>(reinterpret_cast<CREATESTRUCTW*>(lParam)->lpCreateParams);
        window->handle = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(window));
    }
    auto* window = reinterpret_cast<GameWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!window) {
        return DefWindowProcW(hwnd, message, wParam, lParam);
    }
    if (message == WM_NCDESTROY) {
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        window->handle = nullptr;
        return DefWindowProcW(hwnd, message, wParam, lParam);
    }
    return window->HandleMessage(message, wParam, lParam);
}

LRESULT GameWindow::HandleMessage(UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_PAINT:
        Paint();
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_NCHITTEST:
        return movable ? HTCAPTION : HTCLIENT;
    case WM_ENTERSIZEMOVE:
        world.Disconnect(*this);
        return 0;
    case WM_EXITSIZEMOVE:
        world.Snap(*this);
        return 0;
    case WM_CLOSE:
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcW(handle, message, wParam, lParam);
    }
}

void GameWindow::Paint() {
    PAINTSTRUCT paint{};
    HDC screen = BeginPaint(handle, &paint);
    const int width = Width() * scale + 2 * SideMargin();
    const int height = Height() * scale + TopMargin();

    buffer.Paint(screen, width, height, [&](HDC dc) { world.Draw(*this, dc); });
    EndPaint(handle, &paint);
}
