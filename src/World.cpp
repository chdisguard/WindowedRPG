#include "World.h"
#include <stdexcept>

World::World() {
    floorSprites[static_cast<size_t>(FloorTile::Grass)].SetClip(sprites.Load(L"Sprites/floor/grass.png"));
    floorSprites[static_cast<size_t>(FloorTile::Sand)].SetClip(sprites.Load(L"Sprites/floor/sand.png"));
    floorSprites[static_cast<size_t>(FloorTile::Dock)].SetClip(sprites.Load(L"Sprites/floor/dock.png"));
    floorSprites[static_cast<size_t>(FloorTile::Water)].SetClip(sprites.Load(L"Sprites/floor/water.png"));
}

GameWindow& World::AddWindow(HINSTANCE instance, Floor floor, int scale, bool movable, int x, int y) {
    auto window = std::make_unique<GameWindow>(*this, std::move(floor), scale, movable);
    if (!window->Create(instance, x, y)) {
        throw std::runtime_error("Failed to create a game window");
    }
    GameWindow& result = *window;
    windows.push_back(std::move(window));
    result.Show();
    return result;
}

void World::Draw(GameWindow& window, HDC target) const {
    Gdiplus::Graphics graphics(target);
    graphics.Clear(Gdiplus::Color(0, 0, 0));
    // Те же настройки GDI+, что в Windowed: пиксели остаются резкими.
    graphics.SetInterpolationMode(Gdiplus::InterpolationModeNearestNeighbor);
    graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
    graphics.SetCompositingMode(Gdiplus::CompositingModeSourceOver);
    graphics.TranslateTransform(static_cast<float>(window.SideMargin()), static_cast<float>(window.TopMargin()));
    window.Ground().Draw(graphics, window.Scale(), floorSprites);

}
