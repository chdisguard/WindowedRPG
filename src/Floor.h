#pragma once

#include <windows.h>
#include <gdiplus.h>
#include "Sprite.h"

#include <array>
#include <string>
#include <vector>

inline constexpr int TileSize = 48;
inline constexpr int DefaultPixelScale = 2;

inline constexpr int DeckSize = 44;
enum class FloorTile { Empty, Grass, Sand, Dock, Water, Ferry, Platform, Stone };

using FloorSprites = std::array<Sprite, 8>;

class Floor {
public:
    explicit Floor(std::vector<std::string> rows);

    int Columns() const { return static_cast<int>(rows.front().size()); }
    int Rows() const { return static_cast<int>(rows.size()); }
    bool IsPlatform() const { return rows.front() == "p"; }
    bool IsFerry() const { return rows.front() == "f" || IsPlatform(); }
    int CellSize() const { return IsFerry() ? DeckSize : TileSize; }
    FloorTile At(int x, int y) const;
    bool HasTile(int x, int y) const { return At(x, y) != FloorTile::Empty; }
    bool IsWalkable(int x, int y) const;
    bool Contains(float x, float y) const;
    bool CanWalk(float x, float y) const;
    RECT OccupiedBounds() const;
    void Draw(Gdiplus::Graphics& graphics, int scale, const FloorSprites& sprites) const;
    HRGN CreateRegion(int scale) const;
    bool Overlaps(const Floor& other, const RECT& first, const RECT& second, int scale) const;

private:
    std::vector<std::string> rows;
};
