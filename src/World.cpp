#include "Progress.h"
#include <random>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace {
    void ValidateHitbox(Hitbox box) {
        if (!std::isfinite(box.width) || !std::isfinite(box.height) ||
            !std::isfinite(box.offsetX) || !std::isfinite(box.offsetY) ||
            box.width < 0 || box.height < 0) {
            throw std::invalid_argument("Invalid hitbox dimensions or offset");
        }
    }

    struct TileSide {
        int x;
        int y;
        Edge edge;
        int dx;
        int dy;
    };

    std::vector<TileSide> ExposedSides(const Floor& floor) {
        constexpr TileSide directions[] = {
            {0, 0, Edge::Left, -1, 0}, {0, 0, Edge::Right, 1, 0},
            {0, 0, Edge::Top, 0, -1}, {0, 0, Edge::Bottom, 0, 1}
        };
        std::vector<TileSide> sides;
        for (int y = 0; y < floor.Rows(); ++y) {
            for (int x = 0; x < floor.Columns(); ++x) {
                if (!floor.HasTile(x, y)) {
                    continue;
                }
                for (const auto& direction : directions) {
                    if (!floor.HasTile(x + direction.dx, y + direction.dy)) {
                        sides.push_back({x, y, direction.edge, direction.dx, direction.dy});
                    }
                }
            }
        }
        return sides;
    }

    // Прозрачные поля PNG и GIF не входят в размеры видимой части спрайта.
    RECT VisibleBounds(const SpriteFrame& frame, const Gdiplus::Rect& rect) {
        const int width = frame.image->GetWidth();
        const int height = frame.image->GetHeight();
        return {
            rect.X + MulDiv(frame.bounds.left, rect.Width, width),
            rect.Y + MulDiv(frame.bounds.top, rect.Height, height),
            rect.X + MulDiv(frame.bounds.right, rect.Width, width),
            rect.Y + MulDiv(frame.bounds.bottom, rect.Height, height)
        };
    }

    Position RelativeOrigin(const GameWindow& from, const GameWindow& to) {
        const RECT a = from.Bounds();
        const RECT b = to.Bounds();
        return {static_cast<float>(a.left - b.left) / to.Scale(),
                static_cast<float>(a.top - b.top) / to.Scale()};
    }
}

World::World() {
    floorSprites[static_cast<size_t>(FloorTile::Stone)].SetClip(sprites.Load(L"Sprites/atlas/stone.png"));
    floorSprites[static_cast<size_t>(FloorTile::Grass)].SetClip(sprites.Load(L"Sprites/floor/grass.png"));
    floorSprites[static_cast<size_t>(FloorTile::Sand)].SetClip(sprites.Load(L"Sprites/floor/sand.png"));
    floorSprites[static_cast<size_t>(FloorTile::Dock)].SetClip(sprites.Load(L"Sprites/floor/dock.png"));
    floorSprites[static_cast<size_t>(FloorTile::Water)].SetClip(sprites.Load(L"Sprites/floor/water.png"));
    floorSprites[static_cast<size_t>(FloorTile::Platform)].SetClip(sprites.Load(L"Sprites/ferry/stone.png"));
    floorSprites[static_cast<size_t>(FloorTile::Ferry)].SetClip(sprites.Load(L"Sprites/ferry/deck.png"));
}

GameWindow& World::AddWindow(HINSTANCE instance, Floor floor, int scale, bool movable, int x, int y) {
    auto window = std::make_unique<GameWindow>(*this, std::move(floor), scale, movable);
    if (!window->Create(instance, x, y)) {
        throw std::runtime_error("Failed to create a game window");
    }
    for (const auto& character : characters) {
        const int size = character->object.spriteSize;
        window->ReserveSpriteSpace(static_cast<int>(std::ceil(character->footOffset)), (size + 1) / 2 + std::abs(character->pivotX));
    }
    GameWindow& result = *window;
    windows.push_back(std::move(window));
    if (result.Ground().IsFerry()) CreateFerry(result);
    RefreshConnections();
    result.Show();
    return result;
}

void World::Clear() {
    ascending=false;
    marks.clear();
    barriers.clear();
    StopDrag();
    for (auto& v : vessels) v = {};
    crossing.reset();
    lastClick = hovered = nullptr;
    hoverView.Reset();
    connections.clear();
    characters.clear();
    objects.clear();
    windows.clear();
}

Object& World::PlaceObject(GameWindow& window, int tileX, int tileY, const std::wstring& spritePath,
    Hitbox hitbox, bool autoFly) {
    ValidateHitbox(hitbox);
    if (!window.Ground().HasTile(tileX, tileY)) {
        throw std::out_of_range("Object tile is outside the window");
    }
    // Сетка нужна только здесь: переводим клетку в координаты центра объекта.
    Object object{&window, {(tileX + 0.5f) * TileSize, (tileY + 0.5f) * TileSize}, {}};
    object.hitbox = hitbox;
    object.sprite.SetClip(sprites.Load(spritePath));
    if (autoFly) {
        object.flight = std::make_unique<Flight>();
        const auto bounds = window.Bounds();
        if (bounds.left + object.position.x * window.Scale() > (screen.left + screen.right) * 0.5f) {
            object.flight->speed *= -1;
        }
    }
    objects.push_back(std::move(object));
    return objects.back();
}

bool Character::TakeDamage(int amount) {
    if (dancing || amount <= 0 || !Alive()) return false;
    static std::mt19937 rolls(std::random_device{}());
    if (stats && &hp == stats && stats->Has(Dodge) && std::bernoulli_distribution(.2)(rolls)) return false;
    const bool broken = stun > 0;
    stun = 0;
    if (broken) amount += (amount + 1) / 2;
    hp.health = std::max(0, hp.health - amount);
    object.sprite.Flash();
    if (enemy && stats) {
        if (!Alive()) {
            stats->Gain(reward);
            if (boss) stats->defeated=true;
        } else if (!broken && !NotStaggerable && stats->Has(Stagger) && std::bernoulli_distribution(.25)(rolls)) {
            stun = 2;
            knockback = {};
        }
    }
    return true;
}

Character& World::AddCharacter(GameWindow& window, Position position, const CharacterProfile& profile,
    Health* persistent) {
    if (profile.maxHealth <= 0) throw std::invalid_argument("Invalid maximum health");
    if (profile.size <= 0 || profile.clearance < 0 || std::abs(profile.pivotX) > profile.size / 2) {
        throw std::invalid_argument("Invalid character size or pivot");
    }
    ValidateHitbox(profile.hitbox);
    const auto& folder = profile.folder;
    const auto support = profile.support;
    if (support.left < 0 || support.right < 0 || support.top < 0 ||
        support.left + support.right >= TileSize) {
        throw std::invalid_argument("Invalid character footprint");
    }
    if (!profile.aerial && !window.Ground().CanWalk(position.x, position.y)) {
        throw std::out_of_range("Character is outside the window");
    }
    auto character = std::make_unique<Character>(profile.maxHealth, persistent);
    character->aerial=profile.aerial;
    character->boss=profile.boss;
    character->giantSlime=profile.giantSlime;
    character->object.window = &window;
    character->object.position = position;
    character->object.spriteSize = profile.size;
    character->object.hitbox = profile.hitbox;
    character->pivotX = profile.pivotX;

    float highestSole = static_cast<float>(profile.size);
    const std::array directions{L"north", L"south", L"west", L"east"};
    for (size_t i = 0; i < directions.size(); ++i) {
        if (folder.ends_with(L".png")) {
            character->idle[i] = character->walk[i] = &sprites.Load(folder);
        } else {
            character->idle[i] = &sprites.Load(folder + L"/idle_" + directions[i] + L".gif");
            character->walk[i] = &sprites.Load(folder + L"/walk_" + directions[i] + L".gif");
        }
        // Берём самую низкую точку среди всех поз, чтобы при повороте ноги не ушли под край.
        for (const auto* clip : {character->idle[i], character->walk[i]}) {
            for (const auto& frame : *clip) {
                if (!frame.silhouette.empty()) {
                    const float bottom = static_cast<float>(frame.silhouette.back().bottom);
                    const float offset = bottom * character->object.spriteSize / frame.image->GetHeight();
                    highestSole = std::min(highestSole, offset);
                    character->footOffset = std::max(character->footOffset, offset);
                }
            }
        }
    }
    character->footOffset += profile.clearance;
    // У разных кадров подошвы на разной высоте. Оставляем на земле даже самый короткий шаг.
    character->support = support;
    character->support.top += character->footOffset - highestSole;
    if (character->support.top >= TileSize) {
        throw std::invalid_argument("Character footprint is too deep for a tile");
    }
    KeepSupported(*character);
    character->object.sprite.SetClip(*character->idle[static_cast<size_t>(character->facing)]);
    for (const auto& view : windows) {
        view->ReserveSpriteSpace(profile.size + profile.clearance, (profile.size + 1) / 2 + std::abs(profile.pivotX));
    }
    character->stats = stats;
    if (profile.crab) character->dance = &sprites.Load(L"Sprites/atlas/dance.gif");
    character->enemy = profile.enemy;
    character->reward = profile.reward;
    character->NotStaggerable = profile.NotStaggerable;
    if (profile.enemy && profile.smallEnemy) {
        // Отдельный центр полёта позволяет сохранить опору для сброса над пустотой.
        auto& proxy = objects.emplace_back(Object{&window, position, character->object.sprite, profile.size, {}});
        proxy.captive = character.get();
    }
    characters.push_back(std::move(character));
    return *characters.back();
}

bool World::CanPlace(const GameWindow& moving, const RECT& candidate) const {
    for (const auto& window : windows) {
        // Обе палубы при восстановлении проверяем вместе после расчёта их координат.
        if (moving.Ground().IsFerry() && window->Ground().IsFerry()) continue;
        if (moving.Ground().IsPlatform()) {
            const auto b = window->Bounds();
            const auto& floor = window->Ground();
            const int tile = TileSize * moving.Scale();
            for (int y = 0; y < floor.Rows(); ++y)
                for (int x = 0; x < floor.Columns(); ++x) {
                    const int left = b.left + x * tile, top = b.top + y * tile;
                    if (floor.IsWalkable(x, y) && candidate.left < left + tile && candidate.right > left &&
                        candidate.top < top + tile && candidate.bottom > top) return false;
                }
            continue;
        }
        if (window.get() != &moving && moving.Ground().Overlaps(window->Ground(), candidate, window->Bounds(), moving.Scale())) {
            return false;
        }
    }
    return true;
}

void World::Snap(GameWindow& moving) {
    const RECT current = moving.Bounds();
    const int scale = moving.Scale();
    const int tileSize = TileSize * scale;
    const int width = moving.Width() * scale;
    const int height = moving.Height() * scale;
    const int threshold = 30 * scale;
    int bestDistance = threshold + 1;
    RECT best = current;

    // Проверяем открытые стороны тайлов, включая края вырезов внутри формы.
    // Выбираем самое близкое положение, где реальные области окон не перекрываются.
    auto consider = [&](int x, int y) {
        const int distance = std::abs(x - current.left) + std::abs(y - current.top);
        const RECT candidate{x, y, x + width, y + height};
        if (distance < bestDistance && CanPlace(moving, candidate)) {
            bestDistance = distance;
            best = candidate;
        }
    };

    const auto movingSides = ExposedSides(moving.Ground());
    for (const auto& window : windows) {
        if (window.get() == &moving) {
            continue;
        }
        const RECT target = window->Bounds();
        const auto targetSides = ExposedSides(window->Ground());
        for (const auto& side : movingSides) {
            for (const auto& other : targetSides) {
                if (side.dx == -other.dx && side.dy == -other.dy) {
                    // Прикладываем грань одного тайла к противоположной грани второго.
                    consider(target.left + (other.x - side.x - side.dx) * tileSize,
                        target.top + (other.y - side.y - side.dy) * tileSize);
                }
            }
        }
    }
    if (bestDistance <= threshold) {
        moving.Move(best.left, best.top);
    }
    RefreshConnections();
    Redraw();
}

void World::Disconnect(GameWindow& moving) {
    // Во время перетаскивания прежняя дверь между окнами уже не существует.
    std::erase_if(connections, [&](const Connection& connection) {
        return connection.from == &moving || connection.to == &moving;
    });
    for (auto& character : characters) {
        KeepSupported(*character);
    }
    Redraw();
}

void World::RefreshConnections() {
    connections.clear();
    for (const auto& from : windows) {
        if (from->Ground().IsFerry()) continue;
        const RECT a = from->Bounds();
        const int size = TileSize * from->Scale();
        const auto sides = ExposedSides(from->Ground());
        for (const auto& to : windows) {
            if (from == to) {
                continue;
            }
            if (to->Ground().IsFerry()) {
                if (!ferryLocked || to->Ground().IsPlatform())
                    ConnectFerry(*to, *from);
                continue;
            }
            const RECT b = to->Bounds();
            if (from->Scale() != to->Scale() || (b.left - a.left) % size || (b.top - a.top) % size) {
                continue;
            }
            const int dx = (b.left - a.left) / size;
            const int dy = (b.top - a.top) / size;
            // Смотрим именно на края существующих тайлов. Пустая часть окна соединения не создаёт.
            for (const auto& side : sides) {
                if (!to->Ground().HasTile(side.x + side.dx - dx, side.y + side.dy - dy)) {
                    continue;
                }
                const bool horizontal = side.dx != 0;
                const int boundary = horizontal ? side.x + (side.dx > 0) : side.y + (side.dy > 0);
                const int start = horizontal ? side.y : side.x;
                connections.push_back({from.get(), to.get(), side.edge,
                    boundary * TileSize, start * TileSize, (start + 1) * TileSize});
            }
        }
    }
    for (auto& character : characters) {
        KeepSupported(*character);
    }
}

void World::KeepSupported(Character& character) const {
    // При появлении или разрыве стыка часть опоры может оказаться над пустотой.
    if (character.aerial || character.held) return;
    auto& position = character.object.position;
    const auto support = character.support;
    if (CanStand(*character.object.window, position, support)) {
        return;
    }
    if (character.object.window->Ground().IsFerry()) {
        position.x = std::clamp(position.x, support.left, DeckSize - support.right);
        position.y = std::max(position.y, support.top);
        return;
    }
    const float left = std::floor(position.x / TileSize) * TileSize;
    const float top = std::floor(position.y / TileSize) * TileSize;
    position.x = std::clamp(position.x, left + support.left, left + TileSize - support.right);
    position.y = std::max(position.y, top + support.top);
}

bool World::CanStand(const GameWindow& window, Position position, Footprint support) const {
    // Опора меньше тайла, поэтому её углы покрывают все затронутые клетки.
    const float left = position.x - support.left;
    const float right = std::nextafter(position.x + support.right, position.x);
    const float top = position.y - support.top;
    const auto& floor = window.Ground();
    if (!floor.CanWalk(position.x, position.y)) {
        return false;
    }
    for (float x : {left, right}) {
        for (float y : {top, position.y}) {
            if (floor.CanWalk(x, y)) {
                continue;
            }
            // На стыке часть опоры может лежать на полу соседнего окна.
            const bool supported = std::any_of(connections.begin(), connections.end(), [&](const Connection& link) {
                if (link.from != &window) {
                    return false;
                }
                const auto offset = RelativeOrigin(window, *link.to);
                return link.to->Ground().CanWalk(x + offset.x, y + offset.y);
            });
            if (!supported) {
                return false;
            }
        }
    }
    return true;
}

std::vector<const GameWindow*> World::ConnectedWindows(const GameWindow& window) const {
    // Собираем окна, связанные с текущим, чтобы спрайт был виден по обе стороны шва.
    std::vector<const GameWindow*> connected{&window};
    for (size_t i = 0; i < connected.size(); ++i) {
        for (const auto& connection : connections) {
            if (connection.from == connected[i] &&
                std::find(connected.begin(), connected.end(), connection.to) == connected.end()) {
                connected.push_back(connection.to);
            }
        }
    }
    return connected;
}

float World::LimitByCollisions(const Object& mover, float distance, bool horizontal) const {
    const auto& box = mover.hitbox;
    if (distance == 0 || box.width == 0 || box.height == 0) {
        return distance;
    }

    const float x = mover.position.x + box.offsetX;
    const float y = mover.position.y + box.offsetY;
    std::vector<const GameWindow*> connected;
    auto check = [&](const Object& other) {
        const auto& obstacle = other.hitbox;
        if (other.captive || &other == &mover || (other.flight && other.flight->motion != Motion::Outside) ||
            obstacle.width == 0 || obstacle.height == 0) {
            return;
        }
        Position offset{};
        if (other.window != mover.window) {
            if (connections.empty()) {
                return;
            }
            if (connected.empty()) {
                connected = ConnectedWindows(*mover.window);
            }
            if (std::find(connected.begin(), connected.end(), other.window) == connected.end()) {
                return;
            }
            offset = RelativeOrigin(*other.window, *mover.window);
        }

        // Сравниваем центры в координатах одного острова, даже если между ними стык.
        const float dx = other.position.x + offset.x + obstacle.offsetX - x;
        const float dy = other.position.y + offset.y + obstacle.offsetY - y;
        const float halfWidth = (box.width + obstacle.width) / 2;
        const float halfHeight = (box.height + obstacle.height) / 2;
        if (horizontal ? std::abs(dy) >= halfHeight : std::abs(dx) >= halfWidth) {
            return;
        }

        // Проверяем весь путь до ближней грани, чтобы даже быстрый шаг не перескочил ящик.
        const float delta = horizontal ? dx : dy;
        const float radius = horizontal ? halfWidth : halfHeight;
        if (distance > 0 && delta > 0) {
            distance = std::min(distance, std::max(0.0f, delta - radius));
        } else if (distance < 0 && delta < 0) {
            distance = std::max(distance, std::min(0.0f, delta + radius));
        }
    };
    for (const auto& object : objects) {
        check(object);
    }
    for (const auto& character : characters) {
        // Пока крабы танцуют, они не должны запирать героя в кругу.
        if (character->Alive() && !character->aerial && !character->held && !character->dancing)
            check(character->object);
    }
    return distance;
}

std::optional<ScreenExit> World::MoveAlongAxis(Character& character, float distance, bool horizontal) {
    auto& object = character.object;
    const auto support = character.support;
    distance = LimitByCollisions(object, distance, horizontal);
    const Edge edge = horizontal ? (distance < 0 ? Edge::Left : Edge::Right)
                                 : (distance < 0 ? Edge::Top : Edge::Bottom);
    while (std::abs(distance) > 0.0001f) {
        // Разбиваем длинное перемещение на небольшие отрезки, чтобы не перескочить дыру в полу.
        const float step = std::clamp(distance, -TileSize / 2.0f, TileSize / 2.0f);
        distance -= step;
        const Position start = object.position;
        Position candidate = start;
        (horizontal ? candidate.x : candidate.y) += step;
        const RECT view = object.window->Bounds();
        const int zoom = object.window->Scale();
        const float px = view.left + candidate.x * zoom, py = view.top + candidate.y * zoom;
        if (archipelago && !object.window->Ground().IsFerry() &&
            (horizontal ? px < screen.left || px >= screen.right : py < screen.top || py >= screen.bottom)) {
            return ScreenExit{edge, horizontal ? (py-screen.top)/(screen.bottom-screen.top)
                                              : (px-screen.left)/(screen.right-screen.left)};
        }
        if (CrossesBarrier(*object.window,start,candidate)) return std::nullopt;
        if (CanStand(*object.window, candidate, support)) {
            object.position = candidate;
            continue;
        }

        const float sideways = horizontal ? start.y : start.x;
        const float before = horizontal ? start.x : start.y;
        const float after = horizontal ? candidate.x : candidate.y;
        const auto connection = std::find_if(connections.begin(), connections.end(), [&](const Connection& link) {
            return link.from == object.window && link.edge == edge && sideways >= link.start && sideways < link.end &&
                link.boundary >= std::min(before, after) && link.boundary <= std::max(before, after);
        });
        if (connection != connections.end()) {
            // Переводим точку в систему координат соседнего окна, сохраняя дробную часть.
            const Position offset = RelativeOrigin(*object.window, *connection->to);
            const Position destination{candidate.x + offset.x, candidate.y + offset.y};
            if (CanStand(*connection->to, destination, support)) {
                object.position = destination;
                object.window = connection->to;
                continue;
            }
        }

        const RECT bounds = object.window->Bounds();
        const int scale = object.window->Scale();
        // Переход срабатывает, когда передняя сторона опоры пересекает край монитора.
        const float screenX = bounds.left + candidate.x * scale;
        const float screenY = bounds.top + candidate.y * scale;
        const float leadingX = screenX + (step < 0 ? -support.left : support.right) * scale;
        const float leadingY = screenY - (step < 0 ? support.top * scale : 0);
        // Смена сцены возможна только за реальным краем монитора, а не за любой границей острова.
        const float previousScreenX = bounds.left + start.x * scale;
        const float previousScreenY = bounds.top + start.y * scale;
        const bool exitsScreen = horizontal
            ? (previousScreenX >= screen.left && previousScreenX < screen.right &&
                (leadingX < screen.left || leadingX >= screen.right))
            : (previousScreenY >= screen.top && previousScreenY < screen.bottom &&
                (leadingY < screen.top || leadingY >= screen.bottom));
        if (!object.window->Ground().IsFerry() && screen.right > screen.left && screen.bottom > screen.top && exitsScreen) {
            const float along = horizontal ? (screenY - screen.top) / (screen.bottom - screen.top)
                                           : (screenX - screen.left) / (screen.right - screen.left);
            return ScreenExit{edge, std::clamp(along, 0.0f, 1.0f)};
        }

        // При упоре в край пола ищем ближайшую допустимую дробную точку на этом отрезке.
        float low = 0;
        float high = 1;
        for (int i = 0; i < 12; ++i) {
            const float middle = (low + high) / 2;
            Position test = start;
            (horizontal ? test.x : test.y) += step * middle;
            if (CanStand(*object.window, test, support)) {
                low = middle;
            } else {
                high = middle;
            }
        }
        (horizontal ? object.position.x : object.position.y) += step * low;
        break;
    }
    return std::nullopt;
}

std::optional<ScreenExit> World::Move(Character& character, Position velocity, float dt) {
    if (!character.Alive() || character.held || character.stun > 0) return std::nullopt;
    if (character.object.sprite.FlashTime() > 0.86f &&
        (character.knockback.x != 0 || character.knockback.y != 0)) velocity = {};
    const Position previous = character.object.position;
    const auto* previousWindow = character.object.window;
    auto exit = MoveAlongAxis(character, velocity.x * dt, true);
    if (!exit) {
        exit = MoveAlongAxis(character, velocity.y * dt, false);
    }

    if (velocity.x != 0 || velocity.y != 0) {
        if (std::abs(velocity.x) > std::abs(velocity.y)) {
            character.facing = velocity.x > 0 ? Facing::East : Facing::West;
        } else {
            character.facing = velocity.y > 0 ? Facing::South : Facing::North;
        }
    }
    const bool moving = previousWindow != character.object.window ||
        previous.x != character.object.position.x || previous.y != character.object.position.y;
    const size_t direction = static_cast<size_t>(character.facing);
    character.object.sprite.SetClip(*(moving ? character.walk[direction] : character.idle[direction]));
    return exit;
}

void World::Update(float dt) {
    for (auto& tile : floorSprites) {
        tile.Update(dt);
    }
    for (auto& object : objects) {
        object.sprite.Update(dt);
        if (!object.flight || object.flight->motion != Motion::Patrol) continue;

        // Координаты остаются локальными, но патруль ограничен только краями монитора.
        auto& flight = *object.flight;
        flight.time += dt;
        const int origin = object.window->Bounds().left;
        const float scale = static_cast<float>(object.window->Scale());
        const float left = (screen.left - origin) / scale + object.spriteSize * 0.5f;
        const float right = (screen.right - origin) / scale - object.spriteSize * 0.5f;
        if (right <= left) continue;
        auto& x = object.position.x;
        x += flight.speed * dt;
        if (x <= left || x >= right) {
            flight.speed = x <= left ? std::abs(flight.speed) : -std::abs(flight.speed);
            x = std::clamp(x, left, right);
        }
    }
    for (auto& character : characters) {
        if (character->dancing) continue;
        if (character->stun > 0) {
            character->stun = std::max(0.f, character->stun - dt);
            if (character->stun > 0) {
                character->object.sprite.Flash();
                continue;
            }
            character->object.sprite.ClearFlash();
        }
        character->object.sprite.Update(dt);
        auto& impulse = character->knockback;
        if (character->aerial || std::hypot(impulse.x, impulse.y) < 1.f || !character->Visible()) {
            impulse = {};
            continue;
        }
        // Двигаем по обычным правилам пола и стыков. Удар не переносит героя в другую сцену.
        const float decay = std::exp(-8.f * dt);
        const float travel = (1.f - decay) / 8.f;
        MoveAlongAxis(*character, impulse.x * travel, true);
        MoveAlongAxis(*character, impulse.y * travel, false);
        impulse.x *= decay;
        impulse.y *= decay;
    }
}

Gdiplus::Rect Character::SpriteRect(const GameWindow& view) const {
    const Position offset = object.window == &view ? Position{} : RelativeOrigin(*object.window, view);
    const int size = object.spriteSize * view.Scale();
    const int x = std::lround((object.position.x + offset.x - pivotX) * view.Scale()) - size / 2;
    const int y = std::lround((object.position.y + offset.y) * view.Scale()) -
        static_cast<int>(std::ceil(footOffset * view.Scale()));
    return {x, y, size, size};
}

namespace {
    // Кольцо сходится к краю зоны удара, давая время отбежать.
    void DrawSlam(Gdiplus::Graphics& graphics, const Character& slime, int scale) {
        const bool charging = slime.windup > 0;
        if (!charging && slime.cooldown < 1.4f) return;
        const auto feet = slime.object.position;
        const int x = std::lround(feet.x * scale), y = std::lround(feet.y * scale);
        const int radius = 66 * scale;
        if (charging) {
            Gdiplus::SolidBrush area(Gdiplus::Color(68, 242, 40, 62));
            graphics.FillEllipse(&area, x-radius, y-radius, 2*radius, 2*radius);
        }
        const float phase = charging ? 1 - slime.windup / .6f : (1.65f - slime.cooldown) / .25f;
        const int wave = std::lround(radius * std::clamp(phase, 0.f, 1.f));
        Gdiplus::Pen rim(charging ? Gdiplus::Color(255,255,86,67) : Gdiplus::Color(255,255,218,133), 2.f*scale);
        graphics.DrawEllipse(&rim, x-wave, y-wave, 2*wave, 2*wave);
    }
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

    DrawMarks(graphics, window);
    const auto connected = ConnectedWindows(window);

    struct DrawItem {
        const Sprite* sprite;
        Gdiplus::Rect rect;
        int bottom;
    };
    std::vector<DrawItem> queue;
    queue.reserve(objects.size() + characters.size());

    const int scale = window.Scale();
    auto enqueue = [&](const Sprite& sprite, const Gdiplus::Rect& rect) {
        const auto& frame = sprite.CurrentFrame();
        const RECT bounds = VisibleBounds(frame, rect);
        if (frame.silhouette.empty() || bounds.right <= -window.SideMargin() ||
            bounds.left >= window.Width() * scale + window.SideMargin() ||
            bounds.bottom <= -window.TopMargin() || bounds.top >= window.Height() * scale) {
            return;
        }
        queue.push_back({&sprite, rect, bounds.bottom});
    };

    for (const auto& object : objects) {
        if (object.captive || object.flight || std::find(connected.begin(), connected.end(), object.window) == connected.end()) {
            continue;
        }
        const Position offset = object.window == &window ? Position{} : RelativeOrigin(*object.window, window);
        const float halfSize = object.spriteSize / 2.0f;
        const int size = object.spriteSize * scale;
        const int x = std::lround((object.position.x + offset.x - halfSize) * scale);
        const int y = std::lround((object.position.y + offset.y - halfSize) * scale);
        enqueue(object.sprite, {x, y, size, size});
    }
    for (const auto& character : characters) {
        if (!character->aerial && character->Visible() && std::find(connected.begin(), connected.end(), character->object.window) != connected.end()) {
            if (character->giantSlime && character->Alive() && character->object.window == &window)
                DrawSlam(graphics, *character, scale);
            enqueue(character->object.sprite, character->SpriteRect(window));
        }
    }

    // Чем ниже видимый край, тем позже рисуем спрайт. При равенстве сохраняем порядок в очереди.
    std::stable_sort(queue.begin(), queue.end(), [](const DrawItem& a, const DrawItem& b) {
        return a.bottom < b.bottom;
    });
    for (const auto& item : queue) {
        item.sprite->Draw(graphics, item.rect);
    }
}

void World::Redraw() const {
    DrawPower();
    std::vector<Overhang> parts;
    for (const auto& window : windows) {
        parts.clear();
        if (window->Ground().IsFerry()) {
            const int s = window->Scale();
            for (const auto& item : objects) {
                if (!item.captive && item.window == window.get() && !item.flight && item.position.y <= 0) {
                    parts.push_back({&item.sprite.CurrentFrame(), std::lround((item.position.x - 24) * s),
                        std::lround((item.position.y - 24) * s), TileSize * s});
                }
            }
        }
        for (const auto& character : characters) {
            const auto& object = character->object;
            if (character->aerial || !character->Visible() || object.window != window.get()) {
                continue;
            }

            const auto rect = character->SpriteRect(*window);
            const auto& frame = object.sprite.CurrentFrame();
            if (frame.silhouette.empty()) {
                continue;
            }

            // Проверяем только тайлы под видимой частью кадра. На углу добавляем силуэт целиком.
            const auto [left, top, right, bottom] = VisibleBounds(frame, rect);
            const int tile = TileSize * window->Scale();
            bool outside = left < 0 || top < 0;
            for (int y = top / tile; !outside && y * tile < bottom; ++y) {
                for (int x = left / tile; x * tile < right; ++x) {
                    if (!window->Ground().HasTile(x, y)) {
                        outside = true;
                        break;
                    }
                }
            }
            if (outside) {
                parts.push_back({&frame, rect.X, rect.Y, rect.Width});
            }
        }
        window->UpdateShape(parts);
    }
}

bool World::Minimized() const {
    return std::any_of(windows.begin(), windows.end(), [](const auto& window) {
        return IsIconic(window->Handle());
    });
}

void World::RaiseIslands(HWND active) const {
    for (const auto& window : windows) {
        const auto hwnd = window->Handle();
        if (hwnd == active) continue;
        if (IsIconic(hwnd)) ShowWindow(hwnd, SW_SHOWNOACTIVATE);
        SetWindowPos(hwnd, active, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    }
    // Плита может перекрывать тайлы воды. Оставляем её над островами.
    if (auto* deck = Ferry(true))
        SetWindowPos(deck->Handle(), HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

bool World::HasFocus() const {
    const HWND foreground = GetForegroundWindow();
    return std::any_of(windows.begin(), windows.end(), [&](const auto& window) {
        return window->Handle() == foreground;
    });
}
