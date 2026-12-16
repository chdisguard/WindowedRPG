#pragma once
#include "GameWindow.h"

class World {
public:
    World();
    GameWindow& AddWindow(HINSTANCE instance, Floor floor, int scale, bool movable, int x, int y);
    void Draw(GameWindow& window, HDC target) const;

private:
    SpriteLibrary sprites;
    FloorSprites floorSprites;
    std::vector<std::unique_ptr<GameWindow>> windows;
};
