#include "Scene.h"
#include <algorithm>
#include <cmath>

void SceneMap::UpdateRave(float dt) {
    const bool waiting = raveTime < 0;
    raveTime += dt;
    if (raveTime < -0.000001) return;
    if (waiting) {
        world.FreeDancers();
        raveAudio = world.sounds.StartRave();
        raveTime = SoundManager::RaveStartMs / 1000.0;
    }
    // При недоступном аудиоустройстве танец длится до конца записи по игровым часам.
    if (raveAudio && !waiting) {
        const int position = world.sounds.RavePositionMs();
        if (position < 0) raveTime = 0;
        else if (position >= SoundManager::RaveStartMs) raveTime = position / 1000.0;
    } else if (raveTime >= 161.281) {
        raveTime = 0;
    }
    if (!raveTime) world.sounds.StopRave();
    // 125 ударов в минуту. Четыре позы на долю, соседние крабы начинают с разных клешней.
    const size_t frame = size_t(raveTime * 1000 + 420) / 120;
    size_t index = 0;
    for (auto* crab : npcs) {
        if (!crab->dance || !crab->Alive()) continue;
        auto& sprite = crab->object.sprite;
        if (waiting) {
            crab->dancing = true;
            crab->stun = crab->windup = 0;
            crab->knockback = {};
            sprite.ClearFlash();
            sprite.SetClip(*crab->dance);
        }
        if (raveTime) {
            sprite.SetFrame(frame + (index++ % 2) * 4);
        } else {
            crab->dancing = false;
            sprite.SetClip(*crab->idle[size_t(crab->facing)]);
        }
    }
}

void SceneMap::UpdateEnemies(float dt) {
    for (size_t i = 0; i < npcs.size(); ++i) {
        auto& enemy = *npcs[i];
        const auto& profile = current->npcs[i].profile;
        if (!enemy.Alive() || enemy.dancing) continue;
        // Только сабля капитана достаёт до героя в воздухе.
        if (enemy.enemy && !enemy.aerial && (!inAir || profile.boss)) Pursue(enemy, profile, dt);
    }
}

void SceneMap::Pursue(Character& enemy, const CharacterProfile& profile, float dt) {
    enemy.cooldown = std::max(0.f, enemy.cooldown - dt);
    if (!player->Alive() || enemy.held || enemy.stun > 0 || (!inAir && enemy.object.window != player->object.window)) {
        enemy.windup = 0;
        return;
    }
    const auto from = enemy.object.position, to = inAir ? airborne : player->object.position;
    const float dx = to.x - from.x, dy = to.y - from.y;
    const float distance = std::hypot(dx, dy);
    if (!profile.boss && !profile.giantSlime && !enemy.alerted && distance > 190) return;
    // Через пролив или отверстие в острове укусить нельзя.
    for (float d = 4; d < distance; d += 4) {
        if (!enemy.object.window->Ground().CanWalk(from.x + d * dx / distance, from.y + d * dy / distance)) {
            enemy.windup = 0;
            return;
        }
    }
    if (enemy.windup > 0) {
        enemy.windup -= dt;
        if (enemy.windup <= 0) {
            enemy.cooldown = profile.recovery;
            if (distance <= profile.reach + 4 && protection <= 0 && player->TakeDamage(profile.attack)) {
                protection = .65f;
                if (profile.giantSlime) {
                    const float impulse = 460.f / std::max(1.f, distance);
                    player->knockback = {dx * impulse, dy * impulse};
                }
            }
        }
    } else if (distance <= profile.reach) {
        world.Move(enemy, {}, dt);
        if (enemy.cooldown <= 0) {
            enemy.windup = profile.giantSlime ? .6f : .32f;
            enemy.object.sprite.Flash();
        }
    } else {
        float speed = profile.speed;
        if (profile.boss && distance < 140 && enemy.cooldown <= 0) speed *= 2.4f;
        if (profile.giantSlime && enemy.hp.health * 2 <= enemy.hp.maxHealth) speed *= 2.6f;
        world.Move(enemy, {dx * speed / distance, dy * speed / distance}, dt);
    }
}

void SceneMap::UpdateSky(float dt) {
    auto* ground = activeWindows.front();
    // Время появления — первый шаг после победы, в том числе при загрузке старой игры.
    while (stats.defeated && npcs.size() < current->npcs.size()) {
        const auto& next = current->npcs[npcs.size()];
        if (!next.afterCaptain) break;
        npcs.push_back(&world.AddCharacter(*ground, next.position, next.profile));
    }
    const auto b = ground->Bounds(), hero = player->object.window->Bounds();
    const float z = float(ground->Scale());
    const auto feet = player->object.position;
    const Position target = inAir ? Position{airborne.x, airborne.y - 24}
                                  : Position{feet.x + (hero.left - b.left) / z, feet.y + (hero.top - b.top) / z - 8};
    for (size_t i = 0; i < npcs.size(); ++i) {
        auto& bird = *npcs[i];
        const auto& spec = current->npcs[i].profile;
        if (!bird.aerial) continue;
        if (!bird.Alive() || bird.held) {
            bird.sky.Hide();
            continue;
        }
        auto& pos = bird.object.position;
        const float dx = target.x - pos.x, dy = target.y - pos.y, d = std::max(1.f, std::hypot(dx, dy));
        bird.cooldown = std::max(0.f, bird.cooldown - dt);
        if (player->Alive() && bird.stun <= 0) {
            const bool retreat = bird.cooldown > spec.recovery - .56f;
            const float speed = retreat ? -spec.speed * 1.35f : d < 70 ? 164.f : spec.speed;
            if (d < 19 && bird.cooldown <= 0) {
                if (protection <= 0 && player->TakeDamage(spec.attack)) protection = .55f;
                bird.cooldown = spec.recovery;
            }
            pos.x = std::clamp(pos.x + dx / d * speed * dt, (screen.left - b.left) / z + 12,
                               (screen.right - b.left) / z - 12);
            pos.y =
                std::clamp(pos.y + dy / d * speed * dt, (screen.top - b.top) / z + 20, (screen.bottom - b.top) / z - 3);
            bird.facing = dx * speed < 0 ? Facing::West : Facing::East;
            bird.object.sprite.SetClip(*bird.walk[size_t(bird.facing)]);
        }
        const auto r = bird.SpriteRect(*ground);
        bird.sky.Draw(ground->Handle(), bird.object.sprite, {b.left + r.X + r.Width / 2, b.top + r.Y + r.Height / 2},
                      r.Width, 0);
    }
}
