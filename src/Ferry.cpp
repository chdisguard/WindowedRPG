#include "World.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

void World::CreateFerry(GameWindow& deck) {
    const bool stone = deck.Ground().IsPlatform();
    auto& [crystal, remainder, berth, deckOrigin] = vessels[stone];
    if (crystal) throw std::invalid_argument("Only one ferry per scene");
    const auto bounds = deck.Bounds();
    berth = deckOrigin = {bounds.left, bounds.top};
    auto fixture = [&](const wchar_t* path, float y) -> Object& {
        Object part{&deck, {DeckSize / 2.f, y}, {}};
        part.sprite.SetClip(sprites.Load(path));
        part.hitbox = {};
        return objects.emplace_back(std::move(part));
    };
    if (stone) {
        crystal = &fixture(L"Sprites/ferry/cluster.png", 0);
        return;
    }
    fixture(L"Sprites/ferry/rail.png", 0);
    crystal = &fixture(L"Sprites/ferry/crystal.png", -24);
}

void World::ConnectFerry(GameWindow& deck, GameWindow& island) {
    // Для каждой стороны учитываем только реальную длину шва.
    const auto a = deck.Bounds(), b = island.Bounds();
    const int scale = deck.Scale();
    const int tile = TileSize * scale;
    const auto& floor = island.Ground();
    for (int row = 0; row < floor.Rows(); ++row) {
        const int y = b.top + row * tile;
        const int top = std::max<int>(a.top, y);
        const int bottom = std::min<int>(a.bottom, y + tile);
        for (int col = 0; col < floor.Columns(); ++col) {
            if (!floor.IsWalkable(col, row)) continue;
            const int x = b.left + col * tile;
            const int lo = std::max<int>(x, a.left), hi = std::min<int>(x + tile, a.right);
            const bool north = a.top == y + tile;
            if (lo < hi && (north || a.bottom == y)) {
                connections.push_back({&deck, &island, north ? Edge::Top : Edge::Bottom, north ? 0 : DeckSize,
                                       (lo - a.left) / scale, (hi - a.left + scale - 1) / scale});
                connections.push_back({&island, &deck, north ? Edge::Bottom : Edge::Top, (row + int(north)) * TileSize,
                                       (lo - b.left) / scale, (hi - b.left + scale - 1) / scale});
            }
            if (top >= bottom) continue;
            const bool left = a.left == x + tile;
            if (!left && a.right != x) continue;
            auto connect = [&](GameWindow& from, GameWindow& to, bool west, int boundary, int origin) {
                connections.push_back({&from, &to, west ? Edge::Left : Edge::Right, boundary, (top - origin) / scale,
                                       (bottom - origin + scale - 1) / scale});
            };
            connect(deck, island, left, left ? 0 : DeckSize, a.top);
            connect(island, deck, !left, (col + int(left)) * TileSize, b.top);
        }
    }
}

void World::Sail(Vessel& vessel, Position delta) {
    auto& [crystal, remainder, berth, deckOrigin] = vessel;
    auto& deck = *crystal->window;
    const bool stone = deck.Ground().IsPlatform();
    const auto start = deck.Bounds();
    const int scale = deck.Scale();
    const int size = DeckSize * scale;
    // Шаг меньше экранного пикселя не теряется даже на масштабе 1x.
    auto step = [scale](float distance, float& fraction) {
        fraction += distance * scale;
        const int pixels = std::lround(fraction);
        fraction -= pixels;
        return pixels;
    };
    int x = start.left, y = start.top;
    auto slide = [&](bool horizontal, int distance) {
        if (!distance) return;
        int& axis = horizontal ? x : y;
        const int cross = horizontal ? y : x;
        const int low = horizontal ? screen.left : screen.top + 33 * scale;
        const int high = (horizontal ? screen.right : screen.bottom) - size;
        int next = std::clamp(axis + distance, low, high);
        for (const auto& island : windows) {
            if (island.get() == &deck) continue;
            const auto bounds = island->Bounds();
            const auto& floor = island->Ground();
            const int tile = floor.CellSize() * scale;
            for (int row = 0; row < floor.Rows(); ++row) {
                for (int col = 0; col < floor.Columns(); ++col) {
                    if (!floor.HasTile(col, row) || (stone && floor.At(col, row) == FloorTile::Water)) continue;
                    const int tx = bounds.left + col * tile, ty = bounds.top + row * tile;
                    const int across = horizontal ? ty : tx;
                    if (cross + size <= across || cross >= across + tile) continue;
                    const int edge = horizontal ? tx : ty;
                    if (axis + size <= edge) next = std::min(next, edge - size);
                    if (axis >= edge + tile) next = std::max(next, edge + tile);
                }
            }
        }
        // Створки пересекают весь пролив, включая промежуток между соседними тайлами.
        if (horizontal)
            for (const auto& gate : barriers) {
                if (!gate.bit || (openLocks & gate.bit) || gate.start.x != gate.end.x) continue;
                const auto base = windows.front()->Bounds();
                if (cross + size <= base.top + gate.start.y * scale || cross >= base.top + gate.end.y * scale) continue;
                const int wall = base.left + int(gate.start.x) * scale;
                if (axis + size <= wall) next = std::min(next, wall - size);
                if (axis >= wall) next = std::max(next, wall);
            }
        if (next != axis + distance) {
            auto& v = crystal->flight->velocity;
            (horizontal ? v.x : v.y) = 0;
        }
        axis = next;
    };
    slide(true, step(delta.x, remainder.x));
    slide(false, step(delta.y, remainder.y));
    if (archipelago && stone && dragged == crystal) {
        const auto pull = crystal->flight->desired;
        if ((y == screen.top + 33 * scale && pull.y < -1) || (y + size == screen.bottom && pull.y > 1))
            crossing = ScreenExit{pull.y < 0 ? Edge::Top : Edge::Bottom,
                                  (x - screen.left) / float(screen.right - screen.left - size)};
    }
    if (stone && dragged == crystal && (x == screen.left || x + size == screen.right)) {
        const float pull = crystal->flight->desired.x;
        if ((x == screen.left && pull < -1) || (x + size == screen.right && pull > 1))
            crossing = ScreenExit{pull < 0 ? Edge::Left : Edge::Right,
                                  (y - screen.top) / float(screen.bottom - screen.top - size)};
    }
    if (x == start.left && y == start.top) return;
    deck.Move(x, y);
    deckOrigin = {x, y};
    RefreshConnections();
}

std::optional<FerryState> World::FerryPosition(bool stone) const {
    const auto& [crystal, remainder, berth, deckOrigin] = vessels[stone];
    if (!crystal) return std::nullopt;
    // У свёрнутого окна служебные координаты. Запоминаем последнее положение палубы.
    const int size = DeckSize * Ferry(stone)->Scale();
    return FerryState{{(deckOrigin.x - screen.left) / float(screen.right - screen.left - size),
                       (deckOrigin.y - screen.top) / float(screen.bottom - screen.top - size)},
                      crystal->flight ? crystal->flight->slot : -1};
}

void World::RestoreVessels(const std::optional<FerryState>& ferry, const std::optional<FerryState>& platform,
                           bool relayout) {
    // Пока проверяем позиции, оба окна ещё у стартовых причалов. Они могут поменяться местами.
    RECT destinations[2]{};
    for (bool stone : {false, true}) {
        auto* deck = Ferry(stone);
        if (!deck) continue;
        const auto& state = stone ? platform : ferry;
        auto& vessel = vessels[stone];
        const bool keepBerth = relayout && vessel.AtBerth();
        auto& target = destinations[stone];
        target = deck->Bounds();
        vessel.berth = vessel.deckOrigin = {target.left, target.top};
        vessel.remainder = {};
        if (!state) continue;
        if (!keepBerth) {
            const int size = DeckSize * deck->Scale();
            const int x = screen.left + std::lround(state->fraction.x * (screen.right - screen.left - size));
            const int y = std::max(screen.top + 33 * deck->Scale(),
                                   screen.top + std::lround(state->fraction.y * (screen.bottom - screen.top - size)));
            RECT candidate{x, y, x + size, y + size};
            if (CanPlace(*deck, candidate)) target = candidate;
        }
        auto& flight = vessel.crystal->flight;
        if (state->slot >= 0 && !flight) {
            flight = std::make_unique<Flight>();
            flight->motion = Motion::Held;
            flight->slot = state->slot;
        }
    }
    RECT overlap{};
    if (!IntersectRect(&overlap, &destinations[0], &destinations[1])) {
        for (bool stone : {false, true}) {
            if (auto* deck = Ferry(stone)) {
                const auto& dest = destinations[stone];
                deck->Move(dest.left, dest.top);
                vessels[stone].deckOrigin = {dest.left, dest.top};
            }
        }
    }
    RefreshConnections();
}
