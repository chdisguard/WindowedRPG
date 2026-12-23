#include "Scene.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>
#include <unordered_set>
#include <stdexcept>

namespace {
    int AnchoredPosition(Anchor anchor, int start, int end, int size, int offset) {
        switch (anchor) {
        case Anchor::Start:
            return start + offset;
        case Anchor::Center:
            return start + (end - start - size) / 2 + offset;
        case Anchor::End:
            return end - size - offset;
        }
        return start;
    }

    Edge Opposite(Edge edge) {
        switch (edge) {
        case Edge::Left:
            return Edge::Right;
        case Edge::Right:
            return Edge::Left;
        case Edge::Top:
            return Edge::Bottom;
        case Edge::Bottom:
            return Edge::Top;
        }
        return edge;
    }

} // namespace

SceneMap::SceneMap(HINSTANCE instance, CharacterProfile playerProfile)
    : instance(instance), playerProfile(std::move(playerProfile)) {
    POINT cursor{};
    GetCursorPos(&cursor);
    monitor = MonitorFromPoint(cursor, MONITOR_DEFAULTTOPRIMARY);
    screen = MonitorBounds();
    world.stats = &stats;
    world.SetScreen(screen);
}

RECT SceneMap::MonitorBounds() {
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(monitor, &info)) {
        monitor = MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
        if (!GetMonitorInfoW(monitor, &info)) {
            throw std::runtime_error("Failed to read monitor bounds");
        }
    }
    // Используем всю физическую область монитора, включая его настоящие края.
    return info.rcMonitor;
}

void SceneMap::Add(Scene scene) {
    const std::string name = scene.name;
    for (const auto& window : scene.windows) {
        for (const auto& item : window.objects) {
            if (!std::isfinite(item.damageFactor) || item.damageFactor < 0 || item.damageFactor > 10000)
                throw std::invalid_argument("Invalid item damage factor");
            if (!item.powerId.empty() && !powers.emplace(item.powerId, item).second)
                throw std::invalid_argument("Duplicate telekinetic item ID");
        }
    }
    if (name.empty() || !scenes.emplace(name, std::move(scene)).second) {
        throw std::invalid_argument("Scene name must be unique");
    }
}

SceneLayout Scene::Arrange(RECT screen, int maxScale) const {
    if (windows.empty()) {
        throw std::invalid_argument("Scene has no windows");
    }

    if (radiusX) {
        SceneLayout layout{zoom, {}};
        for (const auto& window : windows) {
            const int w = window.floor.Columns() * window.floor.CellSize() * zoom;
            const int h = window.floor.Rows() * window.floor.CellSize() * zoom;
            const int left = screen.left + (screen.right - screen.left - w) / 2 + window.offsetX * zoom;
            const int top = screen.top + (screen.bottom - screen.top - h) / 2 + window.offsetY * zoom;
            layout.windows.push_back({left, top, left + w, top + h});
        }
        return layout;
    }
    // На маленьком экране уменьшаем только целочисленный масштаб. Сами якоря остаются на месте.
    for (int scale = maxScale; scale >= 1; --scale) {
        SceneLayout layout{scale, {}};
        bool fits = true;
        for (const auto& window : windows) {
            // Привязываем к якорю именно видимую форму, даже если в карте есть пустые внешние строки.
            const RECT shape = window.floor.OccupiedBounds();
            const int width = (shape.right - shape.left) * scale;
            const int height = (shape.bottom - shape.top) * scale;
            const int left =
                AnchoredPosition(window.horizontal, screen.left, screen.right, width, window.offsetX * scale);
            const int top =
                AnchoredPosition(window.vertical, screen.top, screen.bottom, height, window.offsetY * scale);
            const int x = left - shape.left * scale;
            const int y = top - shape.top * scale;
            const int cell = window.floor.CellSize() * scale;
            const RECT bounds{x, y, x + window.floor.Columns() * cell, y + window.floor.Rows() * cell};
            fits &= left >= screen.left && top >= screen.top && left + width <= screen.right &&
                    top + height <= screen.bottom;
            layout.windows.push_back(bounds);
        }

        // Проверяем пересечение самих форм, так что два окна могут иметь общую пустую область.
        for (size_t i = 0; i < windows.size() && fits; ++i) {
            for (size_t j = i + 1; j < windows.size(); ++j) {
                fits &= !windows[i].floor.Overlaps(windows[j].floor, layout.windows[i], layout.windows[j], scale);
            }
        }
        if (fits) {
            return layout;
        }
    }
    throw std::runtime_error("Scene does not fit on this monitor");
}

std::optional<ActorState> SceneMap::Entry(const Scene& scene, const SceneLayout& layout, ScreenExit exit) const {
    const Edge entry = Opposite(exit.edge);
    const bool horizontal = entry == Edge::Left || entry == Edge::Right;
    const float desired = horizontal ? screen.top + exit.along * (screen.bottom - screen.top)
                                     : screen.left + exit.along * (screen.right - screen.left);
    if (scene.radiusX) {
        const RECT b = layout.windows[0];
        const float u =
            (horizontal ? (entry == Edge::Left ? screen.left + 8 * layout.scale : screen.right - 8 * layout.scale)
                        : desired);
        const float v =
            (!horizontal ? (entry == Edge::Top ? screen.top + 8 * layout.scale : screen.bottom - 8 * layout.scale)
                         : desired);
        Position p{(u - b.left) / layout.scale, (v - b.top) / layout.scale};
        if (!scene.windows[0].floor.CanWalk(p.x, p.y)) return std::nullopt;
        return ActorState{0, p, player->facing};
    }
    float bestDistance = std::numeric_limits<float>::max();
    std::optional<ActorState> best;
    const int size = TileSize * layout.scale;

    for (size_t i = 0; i < scene.windows.size(); ++i) {
        const auto& floor = scene.windows[i].floor;
        if (floor.IsFerry()) continue;
        const RECT bounds = layout.windows[i];
        for (int y = 0; y < floor.Rows(); ++y) {
            for (int x = 0; x < floor.Columns(); ++x) {
                if (!floor.IsWalkable(x, y)) {
                    continue;
                }
                const int left = bounds.left + x * size;
                const int top = bounds.top + y * size;
                const bool touches = (entry == Edge::Left && left == screen.left) ||
                                     (entry == Edge::Right && left + size == screen.right) ||
                                     (entry == Edge::Top && top == screen.top) ||
                                     (entry == Edge::Bottom && top + size == screen.bottom);
                if (!touches) {
                    continue;
                }

                // Сохраняем положение вдоль границы, подбирая ближайший реально существующий край пола.
                const float start = static_cast<float>(horizontal ? top : left);
                const float along = std::clamp(desired, start + 1, start + size - 1);
                const float distance = std::abs(desired - along);
                if (distance >= bestDistance) {
                    continue;
                }
                bestDistance = distance;
                Position position{(x + 0.5f) * TileSize, (y + 0.5f) * TileSize};
                constexpr float inset = 8; // Немного заходим внутрь новой сцены, чтобы не отлететь обратно.
                if (horizontal) {
                    position.x = x * TileSize + (entry == Edge::Left ? inset : TileSize - inset);
                    position.y = (along - bounds.top) / layout.scale;
                } else {
                    position.x = (along - bounds.left) / layout.scale;
                    position.y = y * TileSize + (entry == Edge::Top ? inset : TileSize - inset);
                }
                best = ActorState{i, position, player->facing};
            }
        }
    }
    return best;
}

void SceneMap::Open(const Scene& scene, const SceneLayout& layout, ActorState hero,
                    const std::vector<ActorState>& savedNPCs) {
    if (hero.window >= scene.windows.size() ||
        !scene.windows[hero.window].floor.CanWalk(hero.position.x, hero.position.y)) {
        throw std::invalid_argument("Player spawn is outside the scene floor");
    }
    // Сцена хранит конфигурацию, World хранит только живые окна текущей сцены.
    air.Reset();
    lightning.Reset();
    gateView.Reset();
    world.openLocks = stats.gates;
    gateTime[0] = gateTime[1] = 0;
    fallTime = 0;
    inAir = world.ascending = false;
    world.sounds.StopRave();
    raveTime = scene.name == "A8" ? -2.0 : 0.0;
    raveAudio = false;
    world.Clear();
    world.archipelago = scene.radiusX != 0;
    world.ferryLocked = scene.name == "C2" && !stats.FerryReady();
    world.marks = scene.marks;
    activeWindows.clear();
    npcs.clear();
    for (size_t i = 0; i < scene.windows.size(); ++i) {
        const auto& descriptor = scene.windows[i];
        if (scene.radiusX && descriptor.floor.IsPlatform() && scene.name != "D7" && !stats.repaired) break;
        const RECT bounds = layout.windows[i];
        const bool sealed = i == 0 && scene.sealedFloor && stats.plates != 7;
        const Floor& floor = sealed ? *scene.sealedFloor : descriptor.floor;
        if (sealed && hero.window == 0 && !floor.CanWalk(hero.position.x, hero.position.y))
            hero.position = scene.playerStart;
        auto& window = world.AddWindow(instance, floor, layout.scale, descriptor.movable, bounds.left, bounds.top);
        activeWindows.push_back(&window);
        for (const auto& object : descriptor.objects) {
            if (CargoBit(object.powerId) & stats.cargo) continue;
            if (!object.powerId.empty() && std::any_of(items.begin(), items.end(), [&](const ItemState& state) {
                    return state.id == object.powerId;
                }))
                continue;
            if (object.powerId.starts_with("wreck")) {
                world.RestoreItem({object.powerId, scene.name, i, {(object.x + .5f) * 48, (object.y + .5f) * 48}},
                                  object.sprite, object.hitbox, object.damageFactor);
                continue;
            }
            auto& item = world.PlaceObject(window, object.x, object.y, object.sprite, object.hitbox, object.autoFly);
            item.spriteSize = object.spriteSize;
            item.powerId = object.powerId;
            item.damageFactor = object.damageFactor;
        }
    }
    for (const auto& state : items) {
        if (state.scene != scene.name) continue;
        const auto& source = powers.at(state.id);
        world.RestoreItem(state, source.sprite, source.hitbox, source.damageFactor);
    }
    // Сразу создаём актёров в нужной позе, чтобы первый кадр совпал с сохранением.
    auto create = [&](const ActorState& state, const CharacterProfile& profile, Health* hp = nullptr) {
        auto& actor = world.AddCharacter(*activeWindows.at(state.window), state.position, profile, hp);
        actor.facing = state.facing;
        actor.object.sprite.SetClip(*actor.idle[static_cast<size_t>(state.facing)]);
        return &actor;
    };
    player = create(hero, playerProfile, &stats);
    protection = .8f;
    respawnTime = 0;
    const auto health = npcHealth.find(scene.name);
    for (size_t i = 0; i < scene.npcs.size(); ++i) {
        const auto& npc = scene.npcs[i];
        if (npc.afterCaptain && (!stats.defeated || i >= savedNPCs.size())) break;
        const ActorState start{npc.window, npc.position};
        npcs.push_back(create(i >= savedNPCs.size() ? start : savedNPCs.at(i), npc.profile));
        if (health != npcHealth.end() && i < health->second.size()) npcs.back()->hp.health = health->second.at(i);
    }
    current = &scene;
    world.BuildBarriers();
    UpdateGates(0);
    world.Redraw();
}

void SceneMap::Start(const std::string& name) {
    const Scene& scene = scenes.at(name);
    items.clear();
    npcHealth.clear();
    rooms.clear();
    if (!testing) returnPoint.reset();
    stats = {};
    stats.health = stats.maxHealth = playerProfile.maxHealth;
    patrolTime = 0;
    Open(scene, scene.Arrange(screen, maxScale), {scene.playerWindow, scene.playerStart});
}

bool SceneMap::Switch(ScreenExit exit) {
    return Travel(exit, false);
}

std::optional<ActorState> SceneMap::PlatformEntry(const Scene& next, SceneLayout& layout, ScreenExit exit) const {
    // Ищем ближайший свободный участок встречного края, сохраняя позицию ног на плите.
    size_t index = 0;
    while (index < next.windows.size() && !next.windows[index].floor.IsPlatform()) ++index;
    if (index == next.windows.size()) return std::nullopt;
    const int size = DeckSize * layout.scale;
    const bool horizontal = exit.edge == Edge::Left || exit.edge == Edge::Right;
    const int low = horizontal ? screen.top + 33 * layout.scale : screen.left;
    const int high = (horizontal ? screen.bottom : screen.right) - size;
    const int desired =
        (horizontal ? screen.top : screen.left) +
        std::lround(exit.along * ((horizontal ? screen.bottom - screen.top : screen.right - screen.left) - size));
    // Оставляем место для парома, припаркованного у встречного края в прошлый раз.
    const auto saved = rooms.find(next.name);
    RECT parked{};
    if (saved != rooms.end() && saved->second.ferry) {
        const auto p = saved->second.ferry->fraction;
        const int left = screen.left + std::lround(p.x * (screen.right - screen.left - size));
        const int top = screen.top + std::lround(p.y * (screen.bottom - screen.top - size));
        parked = {left, top, left + size, top + size};
    }
    int best = INT_MAX;
    for (int y = low; y <= high; ++y) {
        const int x = horizontal ? (exit.edge == Edge::Left ? screen.right - size : screen.left) : y;
        const int top =
            horizontal ? y : (exit.edge == Edge::Top ? screen.bottom - size : screen.top + 33 * layout.scale);
        if (std::abs(y - desired) >= best) continue;
        const RECT candidate{x, top, x + size, top + size};
        RECT overlap{};
        if (IntersectRect(&overlap, &parked, &candidate)) continue;
        bool clear = true;
        for (size_t j = 0; j < next.windows.size(); ++j) {
            if (j != index &&
                next.windows[index].floor.Overlaps(next.windows[j].floor, candidate, layout.windows[j], layout.scale)) {
                clear = false;
                break;
            }
        }
        if (clear) {
            best = std::abs(y - desired);
            layout.windows[index] = candidate;
            if (!best) break;
        }
    }
    if (best == INT_MAX) return std::nullopt;
    return ActorState{index, player->object.position, player->facing};
}

void SceneMap::TransferItems(const std::string& destination, const ActorState& spawn) {
    npcHealth[current->name] = CurrentHealth();
    for (bool stone : {false, true}) {
        auto deck = world.FerryPosition(stone);
        if (deck && deck->slot >= 0) stats.eyes.at(deck->slot) = Eye::Closed;
    }
    world.ReleaseCaptives(stats.eyes);
    world.CaptureItems(items, current->name);
    for (auto& state : items) {
        if (state.inventory) {
            state.scene = destination;
            state.window = spawn.window;
            state.position = {spawn.position.x, spawn.position.y - 30};
        } else if (state.slot >= 0) {
            stats.eyes.at(state.slot) = Eye::Closed;
            state.slot = -1;
        }
    }
}

bool SceneMap::Travel(ScreenExit exit, bool aboard, bool stone) {
    if (aboard && (!stone || (current->radiusX && !stats.repaired))) return false;
    const auto& destination = current->exits[static_cast<size_t>(exit.edge)];
    if (destination.empty()) return false;
    const Scene& next = scenes.at(destination);
    if ((current->flightOnly || next.flightOnly) && (!inAir || !stats.repaired)) return false;
    if (current->name == "E2" && destination == "F2" && world.openLocks != 3) return false;

    auto layout = next.Arrange(screen, maxScale);
    std::optional<ActorState> spawn;
    if (inAir)
        spawn = ActorState{0, next.playerStart, player->facing};
    else if (aboard)
        spawn = PlatformEntry(next, layout, exit);
    else
        spawn = Entry(next, layout, exit);
    if (!spawn) return false;

    RememberRoom();
    TransferItems(destination, *spawn);
    const bool flying = inAir;
    const auto old = rooms.find(destination);
    if (old == rooms.end())
        Open(next, layout, *spawn);
    else {
        const auto& memory = old->second;
        Open(next, layout, *spawn, memory.actors);
        world.RestoreVessels(memory.ferry, aboard ? world.FerryPosition(true) : memory.platform);
    }
    if (flying) ContinueFlight(exit);
    return true;
}

void SceneMap::RefreshMonitor(int scale) {
    const int requested = scale == 0 ? DefaultPixelScale : scale;
    const RECT newScreen = MonitorBounds();
    if (EqualRect(&newScreen, &screen) && requested == maxScale) {
        return;
    }
    const auto ferry = world.FerryPosition();
    const auto platform = world.FerryPosition(true);
    auto snapshot = current && current->radiusX ? std::optional{Snapshot()} : std::nullopt;
    maxScale = requested;
    screen = newScreen;
    world.SetScreen(screen);
    if (atlas) BuildAtlas();
    if (snapshot) {
        const bool shown = IsWindowVisible(activeWindows.front()->Handle());
        Restore(*snapshot);
        if (!shown) ShowIslands(false);
        return;
    }
    if (!current) {
        return;
    }
    const SceneLayout layout = current->Arrange(screen, maxScale);
    for (size_t i = 0; i < activeWindows.size(); ++i) {
        activeWindows[i]->SetLayout(layout.windows[i].left, layout.windows[i].top, layout.scale);
    }
    world.RestoreVessels(ferry, platform, true);
    world.Redraw();
}

bool SceneMap::Update(Position velocity, float dt) {
    if (raveTime != 0) UpdateRave(dt);
    protection = std::max(0.f, protection - dt);
    if (!player->Alive()) {
        respawnTime += dt;
        UpdateFall(dt);
        if (respawnTime >= 1.2f) {
            player->object.window = activeWindows.at(current->playerWindow);
            player->object.position = current->playerStart;
            protection = 2;
            stats.health = stats.maxHealth;
            respawnTime = 0;
        }
    }
    if (stats.Has(Haste)) velocity = {velocity.x * 1.2f, velocity.y * 1.2f};
    if (current->radiusX) {
        if (!inAir) CheckQuest();
        UpdateGates(dt);
        UpdateSky(dt);
        if (!player->Alive() && inAir) EndFlight(false);
        const bool lift = world.HasFocus() && (GetAsyncKeyState(VK_SPACE) & 0x8000);
        if (inAir || (lift && CanAscend())) {
            const auto* before = current;
            SetFlight(lift, velocity, dt);
            return current != before;
        }
    }
    const auto exit = world.Move(*player, velocity, dt);
    const bool switched = exit && Switch(*exit);
    // Патруль идёт в игровом времени, поэтому пауза и загрузка сохраняют фазу движения.
    patrolTime += dt;
    UpdateEnemies(dt);
    world.Update(dt);
    world.UpdatePower(*player, stats.eyes, dt);
    if (!player->Alive()) world.StopDrag();
    if (auto edge = std::exchange(world.crossing, std::nullopt);
        edge && player->Alive() && player->object.window->Ground().IsFerry())
        return Travel(*edge, true, player->object.window->Ground().IsPlatform());
    return switched;
}

const Dialogue* SceneMap::Nearby() const {
    if (!player || !player->Alive()) return nullptr;
    if (inAir) return nullptr;
    if (current->radiusX)
        if (auto* talk = QuestTalk(false)) return talk;
    const auto& hero = player->object;
    if (current->radiusX && !hero.window->Ground().IsFerry()) {
        if (auto* deck = world.Ferry(); deck && world.ferryLocked) {
            const auto b = deck->Bounds(), base = hero.window->Bounds();
            const int z = deck->Scale();
            if (std::hypot((b.left - base.left) / float(z) + 22 - hero.position.x,
                           (b.top - base.top) / float(z) + 22 - hero.position.y) < 64) {
                static const Dialogue locked{
                    L"Осмотреть паром",
                    L"Паромщик",
                    {L"На цепи висит тяжёлый замок. Ключ, должно быть, у боцмана на восточном берегу."}};
                return &locked;
            }
        }
        return nullptr;
    }
    for (size_t i = 0; i < npcs.size(); ++i) {
        const auto& npc = npcs[i]->object;
        const auto& talk = current->npcs[i].dialogue;
        if (npcs[i]->Alive() && !talk.lines.empty() && hero.window == npc.window &&
            std::hypot(hero.position.x - npc.position.x, hero.position.y - npc.position.y) <= 56)
            return &talk;
    }
    if (current->dock.lines.empty()) return nullptr;
    if (hero.window == world.Ferry(true)) return nullptr;
    if (hero.window == world.Ferry()) return &current->dock;
    const auto& floor = hero.window->Ground();
    for (int y = 0; y < floor.Rows(); ++y) {
        for (int x = 0; x < floor.Columns(); ++x) {
            if (floor.At(x, y) == FloorTile::Dock &&
                std::hypot(hero.position.x - (x + .5f) * TileSize, hero.position.y - (y + .5f) * TileSize) <= 54)
                return &current->dock;
        }
    }
    return nullptr;
}

void SceneMap::ShowIslands(bool visible) {
    if (!visible) {
        world.StopDrag();
        air.Hide();
        lightning.Hide();
        gateView.Hide();
        for (auto* a : npcs) a->sky.Hide();
    }
    for (auto* window : activeWindows) {
        ShowWindow(window->Handle(), visible ? SW_SHOW : SW_HIDE);
    }
    world.Redraw();
}

std::vector<int> SceneMap::CurrentHealth() const {
    std::vector<int> values;
    for (const auto* npc : npcs) values.push_back(npc->hp.health);
    return values;
}

Progress SceneMap::Snapshot() const {
    // Храним номер острова и местные координаты, чтобы смена разрешения не сдвигала героя.
    auto capture = [&](const Character& actor) {
        auto it = std::find(activeWindows.begin(), activeWindows.end(), actor.object.window);
        return ActorState{static_cast<size_t>(it - activeWindows.begin()), actor.object.position, actor.facing};
    };
    Progress progress{current->name, stats, capture(*player), {}, patrolTime};
    for (auto* npc : npcs) {
        progress.npcs.push_back(capture(*npc));
    }
    if (current->radiusX)
        progress.extent = {(screen.right - screen.left) * .5f / current->zoom,
                           (screen.bottom - screen.top) * .5f / current->zoom};
    progress.rooms = rooms;
    progress.rooms.erase(current->name);
    if (inAir)
        for (auto& eye : progress.stats.eyes)
            if (eye != Eye::Missing) eye = Eye::Closed;
    progress.items = items;
    world.ReleaseCaptives(progress.stats.eyes);
    progress.platform = world.FerryPosition(true);
    progress.ferry = world.FerryPosition();
    progress.npcHealth = npcHealth;
    progress.npcHealth[current->name] = CurrentHealth();
    world.CaptureItems(progress.items, current->name);
    return progress;
}

// На другом мониторе сначала переносим относительную позицию, затем ищем опору.
void SceneMap::Adapt(Progress& save) const {
    const auto room = scenes.find(save.scene);
    if (room == scenes.end() || !room->second.radiusX || !save.extent.x) return;
    const auto& scene = room->second;
    const Position now{(screen.right - screen.left) * .5f / scene.zoom,
                       (screen.bottom - screen.top) * .5f / scene.zoom};
    if (save.previousMap) {
        // Состав старых групп изменился. Оставляем смерти у сохранившихся индексов.
        for (auto& [id, hp] : save.npcHealth)
            if (scenes.contains(id)) {
                const auto& cast = scenes.at(id).npcs;
                if (hp.size() > cast.size()) hp.resize(cast.size());
                for (size_t i = 0; i < hp.size(); ++i) hp[i] = std::min(hp[i], cast[i].profile.maxHealth);
            }
        save.npcs.clear();
        for (const auto& a : scene.npcs) save.npcs.push_back({a.window, a.position});
        std::erase_if(save.items, [&](const ItemState& item) {
            if (item.id != "boxE2" && item.id != "boxE3") return false;
            if (item.slot >= 0 && size_t(item.slot) < save.stats.eyes.size()) save.stats.eyes[item.slot] = Eye::Closed;
            return true;
        });
        save.previousMap = false;
    } else if (save.extent.x == now.x && save.extent.y == now.y)
        return;
    auto axis = [](float p, float former, float next) {
        auto middle = [](float half) { return 48 * std::ceil((half - 24) / 48) + 24; };
        return middle(next) + std::clamp((p - middle(former)) * next / former, 4 - next, next - 4);
    };
    auto move = [&](const Scene& target, auto& actor, Position fallback) {
        if (actor.window && save.oldAtlas) {
            const bool stone = actor.window == 2;
            actor.window = 0;
            for (size_t i = 1; i < target.windows.size(); ++i)
                if (target.windows[i].floor.IsPlatform() == stone) actor.window = i;
            if (!actor.window) {
                actor.position = fallback;
                return;
            }
        }
        if (actor.window) return;
        auto& p = actor.position;
        p = {axis(p.x, save.extent.x, now.x), axis(p.y, save.extent.y, now.y)};
        const auto& floor = target.windows[0].floor;
        if (floor.CanWalk(p.x, p.y)) return;
        float best = std::numeric_limits<float>::max();
        Position dest = fallback;
        for (int j = 1; j < floor.Rows() - 1; ++j)
            for (int i = 1; i < floor.Columns() - 1; ++i) {
                if (!floor.IsWalkable(i, j)) continue;
                const Position center{(i + .5f) * TileSize, (j + .5f) * TileSize};
                const float distance = std::hypot(center.x - p.x, center.y - p.y);
                if (distance < best) {
                    best = distance;
                    dest = center;
                }
            }
        p = dest;
    };
    if (save.oldAtlas && save.ferry && (scene.windows.size() < 2 || scene.windows[1].floor.IsPlatform())) {
        int slot = save.ferry->slot;
        if (slot >= 0 && size_t(slot) < save.stats.eyes.size()) save.stats.eyes[slot] = Eye::Closed;
        save.ferry.reset();
    }
    move(scene, save.player, scene.playerStart);
    for (size_t i = 0; i < save.npcs.size() && i < scene.npcs.size(); ++i) {
        if (save.oldAtlas)
            save.npcs[i] = {0, scene.npcs[i].position};
        else
            move(scene, save.npcs[i], scene.npcs[i].position);
    }
    for (auto& item : save.items) {
        const auto it = scenes.find(item.scene);
        if (it != scenes.end() && it->second.radiusX) move(it->second, item, it->second.playerStart);
    }
    for (auto& [id, roomState] : save.rooms)
        if (scenes.contains(id)) {
            const auto& target = scenes.at(id);
            for (size_t i = 0; i < roomState.actors.size() && i < target.npcs.size(); ++i)
                move(target, roomState.actors[i], target.npcs[i].position);
        }
    save.extent = now;
    save.oldAtlas = false;
}

bool SceneMap::CanRestore(const Progress& raw) const {
    Progress progress = raw;
    Adapt(progress);
    auto it = scenes.find(progress.scene);
    auto validCount = [](const Scene& scene, size_t count) {
        return count <= scene.npcs.size() &&
               std::all_of(scene.npcs.begin() + count, scene.npcs.end(),
                           [](const SceneCharacter& npc) { return npc.profile.enemy || !npc.dialogue.lines.empty(); });
    };
    if (it == scenes.end() || !validCount(it->second, progress.npcs.size()) || !progress.stats.ValidBuild()) {
        return false;
    }
    for (const auto& [name, values] : progress.npcHealth) {
        const auto room = scenes.find(name);
        if (room == scenes.end() || !validCount(room->second, values.size())) return false;
        for (size_t i = 0; i < values.size(); ++i) {
            if (values[i] < 0 || values[i] > room->second.npcs[i].profile.maxHealth) return false;
        }
    }
    if (it->second.radiusX && progress.scene != "D7" && !progress.stats.repaired) {
        auto unavailable = [&](size_t i) {
            return i < it->second.windows.size() && it->second.windows[i].floor.IsPlatform();
        };
        if (unavailable(progress.player.window) || progress.platform) return false;
        for (auto& a : progress.npcs)
            if (unavailable(a.window)) return false;
        for (auto& item : progress.items)
            if (item.scene == progress.scene && unavailable(item.window)) return false;
    }
    auto eyes = progress.stats.eyes;
    auto validVessel = [&](const std::optional<FerryState>& state, bool stone) {
        if (!state) return true;
        const auto& layout = it->second.windows;
        if (std::none_of(layout.begin(), layout.end(),
                         [stone](const auto& w) { return w.floor.IsFerry() && w.floor.IsPlatform() == stone; }))
            return false;
        const int slot = state->slot;
        if (slot == -1) return true;
        if (slot < 0 || size_t(slot) >= eyes.size() || eyes[slot] != Eye::Open) return false;
        eyes[slot] = Eye::Closed;
        return true;
    };
    if (!validVessel(progress.ferry, false) || !validVessel(progress.platform, true)) return false;
    std::unordered_set<std::string> seen;
    for (const auto& item : progress.items) {
        const auto room = scenes.find(item.scene);
        if (!powers.contains(item.id) || !seen.insert(item.id).second || room == scenes.end() ||
            item.window >= room->second.windows.size() || item.slot < -1 || (item.inventory && item.slot < 0))
            return false;
        if (item.slot >= 0) {
            if (item.scene != progress.scene || size_t(item.slot) >= eyes.size() || eyes[item.slot] != Eye::Open)
                return false;
            eyes[item.slot] = Eye::Closed;
        }
    }
    if (std::find(eyes.begin(), eyes.end(), Eye::Open) != eyes.end()) return false;
    const auto& windows = it->second.windows;
    auto valid = [&](const ActorState& actor) {
        return actor.window < windows.size() && windows[actor.window].floor.CanWalk(actor.position.x, actor.position.y);
    };
    if (!valid(progress.player)) return false;
    auto validActors = [&](const Scene& scene, const std::vector<ActorState>& actors) {
        if (!validCount(scene, actors.size())) return false;
        for (size_t i = 0; i < actors.size(); ++i) {
            const auto& a = actors[i];
            if (a.window >= scene.windows.size()) return false;
            if (scene.npcs[i].profile.aerial) {
                if (a.window || std::abs(a.position.x) > 100000 || std::abs(a.position.y) > 100000) return false;
            } else if (!scene.windows[a.window].floor.CanWalk(a.position.x, a.position.y))
                return false;
        }
        return true;
    };
    for (const auto& [id, state] : progress.rooms)
        if (!scenes.contains(id) || !validActors(scenes.at(id), state.actors) ||
            (state.ferry && state.ferry->slot != -1) || (state.platform && state.platform->slot != -1))
            return false;
    return validActors(it->second, progress.npcs);
}

void SceneMap::Restore(const Progress& raw) {
    Progress progress = raw;
    Adapt(progress);
    if (!CanRestore(progress)) {
        throw std::invalid_argument("Invalid scene in save");
    }
    const Scene& scene = scenes.at(progress.scene);
    items = progress.items;
    rooms = progress.rooms;
    npcHealth = progress.npcHealth;
    stats = progress.stats;
    Open(scene, scene.Arrange(screen, maxScale), progress.player, progress.npcs);
    world.RestoreVessels(progress.ferry, progress.platform);
    world.Redraw();
    patrolTime = progress.patrolTime;
}

void SceneMap::RememberRoom() {
    RoomState state;
    for (const auto* npc : npcs) {
        auto window = std::find(activeWindows.begin(), activeWindows.end(), npc->object.window);
        state.actors.push_back({size_t(window - activeWindows.begin()), npc->object.position, npc->facing});
    }
    state.ferry = world.FerryPosition();
    state.platform = world.FerryPosition(true);
    if (state.ferry) state.ferry->slot = -1;
    if (state.platform) state.platform->slot = -1;
    rooms[current->name] = std::move(state);
}
