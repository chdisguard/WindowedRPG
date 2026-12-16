#pragma once

#include <windows.h>

// У каждого окна своя картинка в памяти. Пересоздаём её только при смене размера.
class BackBuffer {
public:
    BackBuffer() = default;
    BackBuffer(const BackBuffer&) = delete;
    BackBuffer& operator=(const BackBuffer&) = delete;
    ~BackBuffer() { Reset(); }

    template<class Draw>
    void Paint(HDC target, int width, int height, Draw draw) {
        if (width <= 0 || height <= 0) return;
        if (width != size.cx || height != size.cy) {
            Reset();
            dc = CreateCompatibleDC(target);
            image = CreateCompatibleBitmap(target, width, height);
            if (!dc || !image || !SelectObject(dc, image)) {
                Reset();
                draw(target);
                return;
            }
            size = {width, height};
        }
        draw(dc);
        BitBlt(target, 0, 0, width, height, dc, 0, 0, SRCCOPY);
    }

private:
    void Reset() {
        // Сначала освобождаем контекст, чтобы картинка больше не была в него выбрана.
        if (dc) DeleteDC(dc);
        if (image) DeleteObject(image);
        dc = nullptr;
        image = nullptr;
        size = {};
    }

    HDC dc = nullptr;
    HBITMAP image = nullptr;
    SIZE size{};
};
