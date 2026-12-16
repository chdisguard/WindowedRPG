#pragma once

#include <windows.h>
#include <functional>
#include "Floor.h"
#include "BackBuffer.h"

class World;

struct Overhang {
    const SpriteFrame* frame;
    int x, y, size;
    bool operator==(const Overhang&) const = default;
};

class GameWindow {
public:
    GameWindow(World& world, Floor floor, int scale, bool movable);
    ~GameWindow();

    GameWindow(const GameWindow&) = delete;
    GameWindow& operator=(const GameWindow&) = delete;

    bool Create(HINSTANCE instance, int x, int y);
    void Show();
    void Move(int x, int y);
    void SetLayout(int x, int y, int scale);
    void Redraw() const;

    HWND Handle() const { return handle; }
    int Width() const { return floor.Columns() * floor.CellSize(); }
    int Height() const { return floor.Rows() * floor.CellSize(); }
    int Scale() const { return scale; }
    int TopMargin() const { return margin * scale; }
    int SideMargin() const { return sideMargin * scale; }
    void ReserveSpriteSpace(int top, int side);
    void UpdateShape(const std::vector<Overhang>& parts);
    const Floor& Ground() const { return floor; }
    RECT Bounds() const;

private:
    static LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(UINT message, WPARAM wParam, LPARAM lParam);
    void Paint();
    void ApplyRegion(HRGN region);

    BackBuffer buffer;
    World& world;
    Floor floor;
    int scale;
    bool movable;
    HWND handle = nullptr;
    int margin = TileSize;
    int sideMargin = TileSize / 2;
    HRGN floorRegion = nullptr;
    std::vector<Overhang> previousParts;
};
