#include "GameWindow.h"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace {
    // Две волны идут в противофазе. На каждом втором пересечении красная проходит сверху.
    void DrawAura(Gdiplus::Graphics& graphics, const SpriteFrame& frame, int scale, const Aura& aura) {
        using namespace Gdiplus;
        // Рисуем на той же сетке, что и спрайт. Масштабируем только готовые пиксели.
        constexpr int pad = TileSize * 3 / 4;
        constexpr int side = TileSize + 2 * pad;
        Bitmap pixels(side, side, PixelFormat32bppPARGB);
        Graphics lines(&pixels);
        lines.Clear(Color(0, 0, 0, 0));
        lines.SetSmoothingMode(SmoothingModeNone);
        const auto& b = frame.bounds;
        const float sx = TileSize / float(frame.image->GetWidth());
        const float sy = TileSize / float(frame.image->GetHeight());
        const float cx = pad + (b.left + b.right) * sx / 2 - 0.5f;
        const float cy = pad + (b.top + b.bottom) * sy / 2 - 0.5f;
        const float rx = (b.right - b.left) * sx / 2 + 4;
        const float ry = (b.bottom - b.top) * sy / 2 + 4;
        constexpr int crossings = 12, steps = 12, count = crossings * steps;
        Point red[count + 1], blue[count + 1];
        for (int i = 0; i <= count; ++i) {
            const float u = (i - steps / 2) * std::numbers::pi_v<float> / steps;
            const float angle = (u + aura.phase) / (crossings / 2);
            const float x = std::cos(angle), y = std::sin(angle);
            const float wave = 1.8f * std::sin(u) * (1 + 0.25f * std::sin(5 * angle - aura.phase));
            const float curve = 1 / std::sqrt(std::sqrt(x * x * x * x + y * y * y * y));
            auto point = [&](PointF vector, float ripple) {
                const float length = std::hypot(vector.X, vector.Y);
                const float dot = length > 0 ? std::max(0.f, (x * vector.X + y * vector.Y) / length) : 0;
                const float stretch = dot * dot * dot;
                return Point(std::lround(cx + x * (rx * curve + ripple) + stretch * vector.X),
                             std::lround(cy + y * (ry * curve + ripple) + stretch * vector.Y));
            };
            red[i] = point(aura.desired, wave);
            blue[i] = point(aura.actual, -wave);
        }
        Pen fire(Color(255, 255, 35, 54), 1.f);
        Pen ice(Color(255, 0, 174, 255), 1.f);
        if (aura.red) lines.DrawLines(&fire, red, count + 1);
        if (aura.blue) lines.DrawLines(&ice, blue, count + 1);
        if (aura.red && aura.blue) {
            for (int i = 0; i < count; i += steps * 2) lines.DrawLines(&fire, red + i, steps + 1);
        }
        lines.Flush(FlushIntentionSync);
        graphics.DrawImage(&pixels, Rect(-pad * scale, -pad * scale, side * scale, side * scale), 0, 0, side, side,
                           UnitPixel);
    }
} // namespace

void FloatingWindow::Hide() {
    if (handle) ShowWindow(handle, SW_HIDE);
}

void FloatingWindow::Raise() const {
    if (handle && IsWindowVisible(handle)) {
        // Поднимаем только спрайт. Остров-владелец и фокус клавиатуры остаются на месте.
        SetWindowPos(handle, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    }
}

FloatingWindow::~FloatingWindow() {
    Reset();
}

void FloatingWindow::Reset() {
    if (handle) DestroyWindow(handle);
    handle = nullptr;
    lastFrame = nullptr;
}

void FloatingWindow::Draw(HWND owner, const Sprite& sprite, POINT center, int size, int lift, const Aura& aura,
                          bool outlineOnly, bool interactive) {
    if (!IsWindowVisible(owner)) {
        Hide();
        return;
    }
    if (handle && GetWindow(handle, GW_OWNER) != owner) Reset();
    const auto& frame = sprite.CurrentFrame();
    const bool rings = aura.red || aura.blue;
    const int pad = rings ? size * 3 / 4 : 0;
    POINT destination{center.x - size / 2 - pad, center.y - size / 2 - lift - pad};
    if (!rings && lastFrame == &frame && lastSize == size && lastLift == lift) {
        SetWindowPos(handle, nullptr, destination.x, destination.y, 0, 0,
                     SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        return;
    }

    // UpdateLayeredWindow принимает BGRA с предварительным умножением на альфа-канал.
    SIZE extent{size + 2 * pad, size + lift + size / 12 + 2 * pad};
    Overlay(
        owner, destination, extent,
        [&](Gdiplus::Graphics& graphics) {
            graphics.TranslateTransform(float(pad), float(pad));
            const int width = frame.image->GetWidth();
            const int base = MulDiv(frame.bounds.bottom, size, frame.image->GetHeight()) + lift;
            const int middle = MulDiv(frame.bounds.left + frame.bounds.right, size, 2 * width);
            const int radius = MulDiv(frame.bounds.right - frame.bounds.left, size, 2 * width);
            Gdiplus::SolidBrush shadow(Gdiplus::Color(95, 10, 8, 18));
            if (!outlineOnly && lift > 0)
                graphics.FillEllipse(&shadow, middle - radius, base - size / 16, radius * 2, size / 8);
            if (!outlineOnly) sprite.Draw(graphics, {0, 0, size, size});
            if (rings) DrawAura(graphics, frame, size / TileSize, aura);
        },
        interactive);
    lastFrame = rings || sprite.FlashTime() > 0 ? nullptr : &frame;
    lastSize = size;
    lastLift = lift;
}

void FloatingWindow::Overlay(HWND owner, POINT destination, SIZE extent,
                             const std::function<void(Gdiplus::Graphics&)>& paint, bool interactive) {
    lastFrame = nullptr;
    if (!IsWindowVisible(owner)) {
        if (handle) ShowWindow(handle, SW_HIDE);
        return;
    }
    if (handle && GetWindow(handle, GW_OWNER) != owner) Reset();
    if (!handle) {
        WNDCLASSW type{};
        type.hInstance = GetModuleHandleW(nullptr);
        type.lpfnWndProc = [](HWND hwnd, UINT msg, WPARAM w, LPARAM l) -> LRESULT {
            if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
            return DefWindowProcW(hwnd, msg, w, l);
        };
        type.lpszClassName = L"FerrySprite";
        type.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        if (!RegisterClassW(&type) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
            throw std::runtime_error("Failed to register floating sprite window");
        handle = CreateWindowExW(
            WS_EX_LAYERED | (interactive ? 0 : WS_EX_TRANSPARENT) | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
            type.lpszClassName, L"", WS_POPUP, 0, 0, extent.cx, extent.cy, owner, nullptr, type.hInstance, nullptr);
        if (!handle) throw std::runtime_error("Failed to create floating sprite window");
    }

    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = extent.cx;
    info.bmiHeader.biHeight = -extent.cy;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    void* bits = nullptr;
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP image = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    bool drawn = false;
    if (dc && image && bits) {
        HGDIOBJ old = SelectObject(dc, image);
        {
            Gdiplus::Bitmap surface(extent.cx, extent.cy, extent.cx * 4, PixelFormat32bppPARGB,
                                    static_cast<BYTE*>(bits));
            Gdiplus::Graphics graphics(&surface);
            graphics.Clear(Gdiplus::Color(0, 0, 0, 0));
            graphics.SetInterpolationMode(Gdiplus::InterpolationModeNearestNeighbor);
            graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
            paint(graphics);
        }
        POINT source{};
        BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        drawn = UpdateLayeredWindow(handle, nullptr, &destination, &extent, dc, &source, 0, &blend, ULW_ALPHA);
        SelectObject(dc, old);
    }
    if (dc) DeleteDC(dc);
    if (image) DeleteObject(image);
    if (!drawn) throw std::runtime_error("Failed to draw floating sprite");
    if (!IsWindowVisible(handle)) ShowWindow(handle, SW_SHOWNOACTIVATE);
}
