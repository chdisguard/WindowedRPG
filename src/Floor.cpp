#include "Floor.h"

#include <algorithm>
#include <stdexcept>
#include <string_view>

Floor::Floor(std::vector<std::string> rows) : rows(std::move(rows)) {
    if (this->rows.empty() || this->rows.front().empty()) {
        throw std::invalid_argument("Floor cannot be empty");
    }
    bool hasTile = false;
    for (const auto& row : this->rows) {
        if (row.size() != this->rows.front().size()) {
            throw std::invalid_argument("Floor rows must have the same width");
        }
        for (char tile : row) {
            if (std::string_view(".gsdwk").find(tile) == std::string_view::npos &&
                !((tile == 'f' || tile == 'p') && Rows() == 1 && Columns() == 1)) {
                throw std::invalid_argument("Unknown floor tile");
            }
            hasTile = hasTile || tile != '.';
        }
    }
    if (!hasTile) {
        throw std::invalid_argument("Floor must contain at least one tile");
    }
}

FloorTile Floor::At(int x, int y) const {
    if (x < 0 || y < 0 || x >= Columns() || y >= Rows()) {
        return FloorTile::Empty;
    }
    switch (rows[y][x]) {
    case 'k': return FloorTile::Stone;
    case 'g': return FloorTile::Grass;
    case 's': return FloorTile::Sand;
    case 'd': return FloorTile::Dock;
    case 'w': return FloorTile::Water;
    case 'p': return FloorTile::Platform;
    case 'f': return FloorTile::Ferry;
    default: return FloorTile::Empty;
    }
}

bool Floor::IsWalkable(int x, int y) const {
    const FloorTile tile = At(x, y);
    return tile != FloorTile::Empty && tile != FloorTile::Water;
}

bool Floor::Contains(float x, float y) const {
    // Координаты остаются дробными, клетка нужна только для проверки поверхности под ногами.
    return x >= 0 && y >= 0 && x < Columns() * CellSize() && y < Rows() * CellSize() &&
        HasTile(static_cast<int>(x) / TileSize, static_cast<int>(y) / TileSize);
}

bool Floor::CanWalk(float x, float y) const {
    // Вода входит в форму окна, но пешком по ней пока ходить нельзя.
    if (IsFerry()) return Contains(x, y);
    return Contains(x, y) && IsWalkable(static_cast<int>(x) / TileSize, static_cast<int>(y) / TileSize);
}

RECT Floor::OccupiedBounds() const {
    if (IsFerry()) return {0, 0, DeckSize, DeckSize};
    RECT bounds{Columns() * TileSize, Rows() * TileSize, 0, 0};
    for (int y = 0; y < Rows(); ++y) {
        for (int x = 0; x < Columns(); ++x) {
            if (HasTile(x, y)) {
                bounds.left = std::min(bounds.left, static_cast<LONG>(x * TileSize));
                bounds.top = std::min(bounds.top, static_cast<LONG>(y * TileSize));
                bounds.right = std::max(bounds.right, static_cast<LONG>((x + 1) * TileSize));
                bounds.bottom = std::max(bounds.bottom, static_cast<LONG>((y + 1) * TileSize));
            }
        }
    }
    return bounds;
}

HRGN Floor::CreateRegion(int scale) const {
    HRGN region = CreateRectRgn(0, 0, 0, 0);
    const int size = CellSize() * scale;
    // Собираем настоящую форму Win32-окна из всех непустых клеток, включая отверстия внутри.
    for (int y = 0; y < Rows(); ++y) {
        for (int x = 0; x < Columns(); ++x) {
            if (HasTile(x, y)) {
                HRGN tile = CreateRectRgn(x * size, y * size, (x + 1) * size, (y + 1) * size);
                CombineRgn(region, region, tile, RGN_OR);
                DeleteObject(tile);
            }
        }
    }
    return region;
}

bool Floor::Overlaps(const Floor& other, const RECT& first, const RECT& second, int scale) const {
    RECT intersection{};
    if (!IntersectRect(&intersection, &first, &second)) {
        return false;
    }
    // У прямоугольников могут пересекаться пустые углы. Сравниваем настоящие области пола.
    HRGN a = CreateRegion(scale);
    HRGN b = other.CreateRegion(scale);
    OffsetRgn(a, first.left, first.top);
    OffsetRgn(b, second.left, second.top);
    const bool overlaps = CombineRgn(a, a, b, RGN_AND) != NULLREGION;
    DeleteObject(a);
    DeleteObject(b);
    return overlaps;
}

void Floor::Draw(Gdiplus::Graphics& graphics, int scale, const FloorSprites& sprites) const {
    const int size = CellSize() * scale;
    for (int y = 0; y < Rows(); ++y) {
        for (int x = 0; x < Columns(); ++x) {
            const FloorTile tile = At(x, y);
            if (tile == FloorTile::Empty) {
                continue;
            }

            // Пол рисуется тем же спрайтовым рендерером, что предметы и персонажи.
            sprites[static_cast<size_t>(tile)].Draw(graphics, Gdiplus::Rect(x * size, y * size, size, size));
        }
    }
}
