#include "Scene.h"
#include <algorithm>
#include <cmath>

void SceneMap::EndFlight(bool landed) {
    world.ReleasePower();
    inAir = world.ascending = player->held = false;
    air.Hide();
    lightning.Hide();
    if (!landed) {
        fallTime = .43f;
        player->held = true;
        stats.health = 0;
        respawnTime = 0;
    }
}

void SceneMap::UpdateFall(float dt) {
    if (fallTime > 0) {
        fallTime = std::max(0.f, fallTime - dt);
        const auto view = activeWindows[0]->Bounds();
        const int z = current->zoom;
        const float t = 1 - fallTime / .43f;
        if (fallTime > 0)
            air.Draw(activeWindows[0]->Handle(), player->object.sprite,
                     {view.left + int(airborne.x * z), view.top + int((airborne.y - 25 + 39 * t * t) * z)},
                     std::max(1, int((48 - 42 * t * t) * z)), 0);
        else {
            air.Hide();
            player->held = false;
        }
    }
}

bool SceneMap::CanAscend() const {
    return player->Alive() && stats.psi >= 1 && stats.Has(Ascension) && stats.eyes.size() == 5 &&
           std::count(stats.eyes.begin(), stats.eyes.end(), Eye::Missing) == 0;
}

void SceneMap::BeginFlight() {
    // Положение ног остаётся безопасной точкой для загрузки, пока герой в воздухе.
    const auto& hero = player->object;
    const auto b = activeWindows.front()->Bounds();
    const int z = current->zoom;
    world.ReleasePower();
    for (auto& eye : stats.eyes) eye = Eye::Open;
    const auto deck = hero.window->Bounds();
    airborne = {hero.position.x + (deck.left - b.left) / float(z), hero.position.y + (deck.top - b.top) / float(z)};
    inAir = world.ascending = player->held = true;
    flightTime = nextBolt = 0;
    ascent.SetClip(*player->idle[static_cast<size_t>(Facing::South)]);
}

bool SceneMap::LandHero() {
    auto& hero = player->object;
    const auto b = activeWindows.front()->Bounds();
    const int z = current->zoom;
    for (auto* window : activeWindows) {
        const auto w = window->Bounds();
        Position p{airborne.x + (b.left - w.left) / float(z), airborne.y + (b.top - w.top) / float(z)};
        if (!world.CanStand(*window, p, player->support)) continue;
        hero.window = window;
        hero.position = p;
        return true;
    }

    return false;
}

void SceneMap::SetFlight(bool pressed, Position v, float dt) {
    if (!inAir) {
        if (!pressed || !CanAscend()) return;
        BeginFlight();
    }
    if (!stats.pendant) stats.psi = std::max(0.f, stats.psi - 18 * dt);
    if (!pressed || stats.psi <= 0) {
        EndFlight(LandHero());
        return;
    }
    auto* ground = activeWindows.front();
    const auto b = ground->Bounds();
    const int z = ground->Scale();
    flightTime += dt;
    airborne.x += v.x * dt;
    airborne.y += v.y * dt;
    int x = b.left + std::lround(airborne.x * z), y = b.top + std::lround(airborne.y * z);
    if (x < screen.left || x >= screen.right || y < screen.top || y >= screen.bottom) {
        const Edge side = x < screen.left     ? Edge::Left
                          : x >= screen.right ? Edge::Right
                          : y < screen.top    ? Edge::Top
                                              : Edge::Bottom;
        float along = side == Edge::Left || side == Edge::Right ? float(y - screen.top) / (screen.bottom - screen.top)
                                                                : float(x - screen.left) / (screen.right - screen.left);
        if (Travel({side, std::clamp(along, 0.f, 1.f)}, false)) return;
        x = std::clamp<int>(x, screen.left, screen.right - 1);
        y = std::clamp<int>(y, screen.top, screen.bottom - 1);
        airborne = {float(x - b.left) / z, float(y - b.top) / z};
    }

    world.Update(dt);
    POINT cursor{x, y};
    GetCursorPos(&cursor);
    world.Storm({float(cursor.x), float(cursor.y)}, flightTime, dt);
    UpdateEnemies(dt);
    if (!player->Alive()) {
        EndFlight(false);
        return;
    }
    ascent.Update(dt);
    const int lift = (10 + int(2 * std::sin(flightTime * 5))) * z;
    const int top = y - 38 * z - lift;
    const int eyes = ascent.CurrentFrame().bounds.top + 7;
    // Свет следует за лицом в каждом исходном кадре дыхания героя.
    air.Overlay(ground->Handle(), {x - 24 * z, top}, {48 * z, 48 * z}, [&](Gdiplus::Graphics& g) {
        ascent.Draw(g, {0, 0, 48 * z, 48 * z});
        const bool pulse = int(flightTime * 10) % 2;
        for (int side : {-1, 1}) {
            const int eye = side < 0 ? 20 : 24;
            Gdiplus::SolidBrush light(side < 0 ? Gdiplus::Color(255, 255, 36, 55) : Gdiplus::Color(255, 28, 165, 255));
            Gdiplus::SolidBrush core(Gdiplus::Color(255, 240, 254, 255));
            g.FillRectangle(&light, (eye - 1) * z, eyes * z, 4 * z, 2 * z);
            g.FillRectangle(&core, eye * z, eyes * z, (1 + int(pulse)) * z, z);
            for (int i = 0; i < 3; ++i) {
                int phase = (int(flightTime * 24) + 11 * i) % 30;
                int dx = 23 + side * (8 + i * 2 + int(2 * std::sin((phase + i) * .3f)));
                g.FillRectangle(&light, dx * z, (40 - phase) * z, z, 2 * z);
            }
        }
    });
    if (flightTime < nextBolt) return;
    nextBolt = flightTime + .05f;
    DrawLightning({x - z, top + eyes * z});
    air.Raise();
}

void SceneMap::DrawLightning(POINT eyes) {
    auto* ground = activeWindows.front();
    const auto b = ground->Bounds();
    const int z = ground->Scale();
    // Ограничиваем слой областью между глазами и целями, особенно на широких экранах.
    std::vector<POINT> targets;
    for (int side : {-1, 1})
        targets.push_back({eyes.x + side * 38 * z, eyes.y + int(18 * z * std::sin(12 * flightTime + side))});
    for (const auto& item : world.objects) {
        if (item.captive) continue;
        auto w = item.window->Bounds();
        targets.push_back({w.left + int(item.position.x * z),
                           w.top + int((item.position.y - (item.flight ? item.flight->lift : 0)) * z)});
    }
    for (auto* npc : npcs)
        if (npc->Alive()) {
            auto r = npc->SpriteRect(*ground);
            targets.push_back({b.left + r.X + r.Width / 2, b.top + r.Y + r.Height / 2});
        }
    RECT bounds{eyes.x, eyes.y, eyes.x, eyes.y};
    for (auto t : targets) {
        bounds.left = std::min(t.x, bounds.left);
        bounds.right = std::max(t.x, bounds.right);
        bounds.top = std::min(t.y, bounds.top);
        bounds.bottom = std::max(t.y, bounds.bottom);
    }
    InflateRect(&bounds, 16 * z, 16 * z);
    lightning.Overlay(ground->Handle(), {bounds.left, bounds.top},
                      {bounds.right - bounds.left, bounds.bottom - bounds.top}, [&](Gdiplus::Graphics& g) {
                          using namespace Gdiplus;
                          unsigned seed = unsigned(flightTime * 20) + 17;
                          auto jitter = [&]() {
                              seed = 1664525u * seed + 1013904223u;
                              return (int(seed >> 28) - 8) * z;
                          };
                          int n = 0;
                          for (auto t : targets) {
                              const bool blue = n++ % 2;
                              Point a(eyes.x - bounds.left + (blue ? 2 : -2) * z, eyes.y - bounds.top);
                              Point dest(t.x - bounds.left, t.y - bounds.top);
                              int steps = std::max(4, int(std::hypot(dest.X - a.X, dest.Y - a.Y) / (12 * z)));
                              Pen glow(Color(145, blue ? 20 : 255, blue ? 136 : 32, blue ? 255 : 53), float(3 * z));
                              Pen core(Color(255, blue ? 161 : 255, blue ? 242 : 186, blue ? 255 : 153), float(z));
                              Point last = a;
                              for (int j = 1; j <= steps; ++j) {
                                  Point p(a.X + (dest.X - a.X) * j / steps, a.Y + (dest.Y - a.Y) * j / steps);
                                  if (j < steps) {
                                      p.X += jitter();
                                      p.Y += jitter();
                                  }
                                  g.DrawLine(&glow, last, p);
                                  g.DrawLine(&core, last, p);
                                  if (j % 5 == 2) g.DrawLine(&core, p, Point(p.X + 2 * jitter(), p.Y + 2 * jitter()));
                                  last = p;
                              }
                          }
                      });
}

void SceneMap::ContinueFlight(ScreenExit exit) {
    const auto bounds = activeWindows[0]->Bounds();
    const int z = current->zoom;
    const float u = exit.edge == Edge::Left    ? screen.right - 10 * z
                    : exit.edge == Edge::Right ? screen.left + 10 * z
                                               : screen.left + exit.along * (screen.right - screen.left);
    const float v = exit.edge == Edge::Top      ? screen.bottom - 12 * z
                    : exit.edge == Edge::Bottom ? screen.top + 36 * z
                                                : screen.top + exit.along * (screen.bottom - screen.top);
    BeginFlight();
    airborne = {(u - bounds.left) / z, (v - bounds.top) / z};
}
