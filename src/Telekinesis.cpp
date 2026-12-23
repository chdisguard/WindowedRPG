#include "Progress.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace {
    float AdvancePhase(float phase, float rate, float dt) {
        return std::fmod(phase + rate * dt, 12 * std::numbers::pi_v<float>);
    }

    POINT Center(const Object& item) {
        const auto bounds = item.window->Bounds();
        const int scale = item.window->Scale();
        return {bounds.left + std::lround(item.position.x * scale), bounds.top + std::lround(item.position.y * scale)};
    }

    int Lift(const Object& item) {
        if (!item.flight) return 0;
        const auto& f = *item.flight;
        const float height =
            f.motion == Motion::Patrol ? std::min(f.time * 3, 1.f) * (6 + 1.5f * std::sin(f.time * 4)) : f.lift;
        return std::lround(height * item.window->Scale());
    }

    Position Limited(Position v, float limit) {
        const float length = std::hypot(v.x, v.y);
        if (length <= limit) return v;
        return {v.x * limit / length, v.y * limit / length};
    }

    void Constrain(Object& item, RECT screen) {
        const auto bounds = item.window->Bounds();
        const float scale = float(item.window->Scale());
        const auto& frame = item.sprite.CurrentFrame();
        const auto b = frame.bounds;
        const float sx = float(item.spriteSize) / frame.image->GetWidth();
        const float sy = float(item.spriteSize) / frame.image->GetHeight();
        const float half = item.spriteSize / 2.f;
        auto clamp = [](float& p, float& speed, float low, float high) {
            if (low > high) return;
            if (p < low || p > high) {
                p = std::clamp(p, low, high);
                speed = 0;
            }
        };
        auto& v = item.flight->velocity;
        clamp(item.position.x, v.x, (screen.left - bounds.left) / scale + half - b.left * sx,
              (screen.right - bounds.left) / scale + half - b.right * sx);
        clamp(item.position.y, v.y, (screen.top - bounds.top) / scale + half - b.top * sy + item.flight->lift,
              (screen.bottom - bounds.top) / scale + half - b.bottom * sy);
    }
} // namespace

Object* World::Pick(POINT point) {
    Object* best = nullptr;
    long bottom = LONG_MIN;
    for (auto& item : objects) {
        if (auto* actor = item.captive) {
            if (!stats || !stats->Has(Grip) || actor->dancing || !actor->Alive()) continue;
            if (!item.flight) {
                item.window = actor->object.window;
                item.position = actor->object.position;
                item.position.x -= actor->pivotX;
                item.position.y += item.spriteSize / 2.f - actor->footOffset;
                item.sprite = actor->object.sprite;
            }
        } else if (!VesselOf(&item) && item.powerId.empty())
            continue;
        if (!item.flight && item.powerId.starts_with("box") &&
            std::any_of(marks.begin(), marks.end(), [&](const Landmark& m) {
                return m.kind == 'b' && (stats->gates & m.bit) &&
                       std::hypot(item.position.x - m.at.x, item.position.y - m.at.y) <= 21;
            }))
            continue;
        if (ferryLocked && VesselOf(&item) && !item.window->Ground().IsPlatform()) continue;
        const auto& frame = item.sprite.CurrentFrame();
        const auto center = Center(item);
        const int size = item.spriteSize * item.window->Scale();
        const int x = point.x - center.x + size / 2;
        const int y = point.y - center.y + size / 2 + Lift(item);
        if (x < 0 || y < 0 || x >= size || y >= size) continue;
        POINT pixel{int(x * frame.image->GetWidth() / size), int(y * frame.image->GetHeight() / size)};
        if (!std::any_of(frame.silhouette.begin(), frame.silhouette.end(),
                         [&](const RECT& run) { return PtInRect(&run, pixel); }))
            continue;
        const long depth =
            item.flight ? LONG_MAX : center.y + MulDiv(frame.bounds.bottom, size, frame.image->GetHeight());
        if (depth >= bottom) {
            bottom = depth;
            best = &item;
        }
    }
    return best;
}

int World::ActiveEye() const {
    return dragged ? dragged->flight->slot : -1;
}

void World::StopDrag() {
    if (!dragged) return;
    const HWND owner = dragged->window->Handle();
    dragged->flight->desired = {};
    dragged = nullptr;
    if (GetCapture() == owner) ReleaseCapture();
}

bool World::Mouse(const MSG& message, std::vector<Eye>& eyes) {
    // WM_PAINT должен дойти до оконной процедуры, иначе очередь никогда не опустеет.
    if (ascending) return message.message >= WM_MOUSEFIRST && message.message <= WM_MOUSELAST;
    if (message.message == WM_LBUTTONUP && dragged) {
        StopDrag();
        return true;
    }
    if (message.message != WM_LBUTTONDOWN && message.message != WM_LBUTTONDBLCLK && message.message != WM_RBUTTONDOWN)
        return false;
    Object* item = Pick(message.pt);
    if (!item) return false;
    // Второй щелчок по отдельному слою тоже должен оставить клавиатуру у острова.
    if (!HasFocus()) SetForegroundWindow(item->window->Handle());
    StopDrag();
    if (message.message == WM_RBUTTONDOWN) {
        lastClick = nullptr;
        if (!item->flight || item->flight->slot < 0) return false;
        auto& f = *item->flight;
        eyes.at(f.slot) = Eye::Closed;
        if (auto* vessel = VesselOf(item)) {
            item->flight.reset();
            vessel->remainder = {};
            return true;
        }
        f.slot = -1;
        f.motion = Motion::Falling;
        f.contacts.clear();
        f.velocity = {};
        return true;
    }

    if (archipelago && item->window->Ground().IsPlatform() && !stats->repaired && VesselOf(item)) return true;
    if (stats && stats->psi < 1) return true;
    if (!item->flight || item->flight->slot < 0) {
        const auto free = std::find(eyes.begin(), eyes.end(), Eye::Closed);
        if (free == eyes.end()) return false;
        if (!item->flight) {
            item->flight = std::make_unique<Flight>();
            item->flight->phase = hoverPhase;
        }
        auto& f = *item->flight;
        if (f.motion == Motion::Patrol && f.time > 0) {
            f.lift = Lift(*item) / float(item->window->Scale());
            f.velocity.x = f.speed;
        }
        f.slot = static_cast<int>(free - eyes.begin());
        *free = Eye::Open;
        if (item->captive) {
            item->captive->held = true;
            item->captive->knockback = {};
        }
    }
    auto& f = *item->flight;
    const bool lifted = f.motion != Motion::Held;
    // После подъёма второй щелчок приходит уже в другое HWND.
    const bool twice = !VesselOf(item) && lastClick == item && message.time - clickTime <= GetDoubleClickTime() &&
                       std::abs(message.pt.x - clickPoint.x) <= GetSystemMetrics(SM_CXDOUBLECLK) / 2 &&
                       std::abs(message.pt.y - clickPoint.y) <= GetSystemMetrics(SM_CYDOUBLECLK) / 2;
    lastClick = twice ? nullptr : item;
    clickPoint = message.pt;
    clickTime = message.time;
    if (twice || f.motion == Motion::Inventory) {
        f.contacts.clear();
        f.velocity = {};
    }
    f.motion = twice ? Motion::Inventory : Motion::Held;
    if (twice)
        sounds.PlayEvent(Sound::Store);
    else if (lifted)
        sounds.PlayEvent(Sound::Lift);
    if (!twice) {
        dragged = item;
        const POINT p = Center(*item);
        const float scale = float(item->window->Scale());
        grab = {(p.x - message.pt.x) / scale, (p.y - message.pt.y) / scale};
        SetCapture(item->window->Handle());
    }
    return true;
}

void World::ReleaseCaptives(std::vector<Eye>& eyes) const {
    // При выходе из сцены или загрузке враг остаётся на последней безопасной опоре.
    for (const auto& item : objects)
        if (item.captive && item.flight && item.flight->slot >= 0) eyes.at(item.flight->slot) = Eye::Closed;
}

void World::Land(Object& item) {
    const auto center = Center(item);
    if (auto* actor = item.captive) {
        for (const auto& window : windows) {
            const auto b = window->Bounds();
            const float scale = float(window->Scale());
            Position feet{(center.x - b.left) / scale + actor->pivotX,
                          (center.y - b.top) / scale + actor->footOffset - item.spriteSize / 2.f};
            if (!CanStand(*window, feet, actor->support)) continue;
            actor->object.window = window.get();
            actor->object.position = feet;
            break;
        }
        actor->held = false;
        item.flight.reset();
        return;
    }
    for (const auto& window : windows) {
        const auto bounds = window->Bounds();
        const float scale = float(window->Scale());
        const Position p = item.window == window.get()
                               ? item.position
                               : Position{(center.x - bounds.left) / scale, (center.y - bounds.top) / scale};
        if (!window->Ground().Contains(p.x, p.y)) continue;
        item.position = p;
        item.window = window.get();
        // Если край обрезал бы предмет, оставляем его на отдельном слое без подъёма.
        const auto& frame = item.sprite.CurrentFrame();
        const auto b = frame.bounds;
        const float sx = float(item.spriteSize) / frame.image->GetWidth();
        const float sy = float(item.spriteSize) / frame.image->GetHeight();
        for (long x : {b.left, b.right - 1}) {
            for (long y : {b.top, b.bottom - 1}) {
                if (!window->Ground().Contains(p.x + x * sx - item.spriteSize / 2.f,
                                               p.y + y * sy - item.spriteSize / 2.f)) {
                    item.flight->motion = Motion::Outside;
                    return;
                }
            }
        }
        item.flight.reset();
        return;
    }
    // Между островами нет окна для наземной отрисовки. Оставляем предмет на том же месте.
    item.flight->motion = Motion::Outside;
}

void World::CheckImpacts(Object& item, Position start) {
    auto& flight = *item.flight;
    const auto& frame = item.sprite.CurrentFrame();
    if (item.damageFactor <= 0 || frame.silhouette.empty()) return;
    const float sx = float(item.spriteSize) / frame.image->GetWidth();
    const float sy = float(item.spriteSize) / frame.image->GetHeight();
    const float half = item.spriteSize * 0.5f;
    const float scale = float(item.window->Scale());
    const auto delta = Position{item.position.x - start.x, item.position.y - start.y};
    const float speed = std::hypot(flight.velocity.x, flight.velocity.y);
    Character* target = nullptr;
    float first = 2.f;
    for (const auto& actor : characters) {
        if (!actor->Alive() || actor->held || actor->dancing) continue;
        // Квестовые собеседники нужны до конца путешествия.
        if (archipelago && !actor->enemy && &actor->hp != stats) continue;
        const auto& body = actor->object.sprite.CurrentFrame();
        if (body.silhouette.empty()) continue;
        // Летящий предмет может задеть голову. Берём видимое тело в координатах окна предмета.
        const auto rect = actor->SpriteRect(*item.window);
        const float ax = float(actor->object.spriteSize) / body.image->GetWidth();
        const float ay = float(actor->object.spriteSize) / body.image->GetHeight();
        const float x = rect.X / scale + half;
        const float y = rect.Y / scale + half + flight.lift;
        const float left = x + body.bounds.left * ax - frame.bounds.right * sx;
        const float right = x + body.bounds.right * ax - frame.bounds.left * sx;
        const float top = y + body.bounds.top * ay - frame.bounds.bottom * sy;
        const float bottom = y + body.bounds.bottom * ay - frame.bounds.top * sy;

        // Пересекаем интервалы по обеим осям на всём пути за шаг симуляции.
        float entry = 0, exit = 1;
        auto crosses = [&](float p, float step, float low, float high) {
            if (step == 0) return p >= low && p <= high;
            const float a = (low - p) / step, b = (high - p) / step;
            entry = std::max(entry, std::min(a, b));
            exit = std::min(exit, std::max(a, b));
            return entry <= exit;
        };
        auto& contacts = flight.contacts;
        auto previous = std::find(contacts.begin(), contacts.end(), actor.get());
        const bool hit = crosses(start.x, delta.x, left, right) && crosses(start.y, delta.y, top, bottom);
        if (hit && previous == contacts.end() && speed >= 60.f) {
            if (entry < first) {
                first = entry;
                target = actor.get();
            }
            continue;
        }
        const bool inside = hit && exit >= 1;
        if (inside && previous == contacts.end())
            contacts.push_back(actor.get());
        else if (!inside && previous != contacts.end())
            contacts.erase(previous);
    }
    if (!target) return;

    // Возвращаемся к первому касанию, чтобы предмет не пробил цель за один шаг.
    item.position = {start.x + delta.x * first, start.y + delta.y * first};
    flight.contacts.push_back(target);
    if (target->TakeDamage(std::lround(item.damageFactor * speed))) {
        if (target->enemy) target->alerted = true;
        if (target->stun <= 0) target->knockback = flight.velocity;
    }
    item.sprite.Flash();
    flight.velocity.x *= -0.5f;
    flight.velocity.y *= -0.5f;
    sounds.PlayEvent(speed >= 170.f ? Sound::HeavyHit : Sound::Hit);
}

void World::UpdatePower(Character& player, std::vector<Eye>& eyes, float dt) {
    POINT cursor{};
    GetCursorPos(&cursor);
    if (dragged && (GetCapture() != dragged->window->Handle() || !HasFocus())) StopDrag();
    if (dragged && (std::abs(cursor.x - clickPoint.x) > GetSystemMetrics(SM_CXDRAG) ||
                    std::abs(cursor.y - clickPoint.y) > GetSystemMetrics(SM_CYDRAG)))
        lastClick = nullptr;
    const float strength = stats ? stats->Strength() : 1.f;
    if (stats) {
        if (dragged) {
            stats->psi = std::max(0.f, stats->psi - 10.f * dt);
            if (stats->psi <= 0) StopDrag();
        } else {
            const bool free = std::find(eyes.begin(), eyes.end(), Eye::Open) == eyes.end();
            const float rate = free && stats->Has(Recharge) ? 80.f : 12.f;
            stats->psi = std::min(float(stats->MaxPsi()), stats->psi + rate * dt);
        }
    }
    hoverPhase = AdvancePhase(hoverPhase, 18, dt);
    hovered = !dragged && std::find(eyes.begin(), eyes.end(), Eye::Closed) != eyes.end() ? Pick(cursor) : nullptr;
    if (hovered && hovered->flight && hovered->flight->motion == Motion::Falling) hovered = nullptr;
    for (auto& item : objects) {
        if (!item.flight || item.flight->motion == Motion::Patrol) continue;
        auto& f = *item.flight;
        if (f.motion == Motion::Outside) {
            Constrain(item, screen);
            continue;
        }
        if (f.motion == Motion::Falling) {
            f.lift = std::max(0.f, f.lift - 45 * dt);
            if (f.lift == 0) {
                Land(item);
                sounds.PlayEvent(Sound::Land);
            }
            continue;
        }
        if (item.captive && item.captive->stun > 0) item.sprite.Flash();
        f.time += dt;
        f.phase = AdvancePhase(f.phase, &item == dragged ? 56.f : 30.f, dt);
        if (auto* vessel = VesselOf(&item)) {
            const auto center = Center(item);
            const float s = float(item.window->Scale());
            const Position pull{(cursor.x - center.x) / s + grab.x, (cursor.y - center.y) / s + grab.y};
            f.desired = dragged == &item ? Limited({pull.x * 4 * strength, pull.y * 4 * strength},
                                                   (item.window->Ground().IsPlatform() ? 156.f : 52.f) * strength)
                                         : Position{};
            const float response = 1 - std::exp(-dt * 9.f);
            f.velocity.x += (f.desired.x - f.velocity.x) * response;
            f.velocity.y += (f.desired.y - f.velocity.y) * response;
            Sail(*vessel, {f.velocity.x * dt, f.velocity.y * dt});
            continue;
        }
        f.lift = std::min(f.lift + dt * 32, 7 + std::sin(f.time * 4));
        const auto bounds = item.window->Bounds();
        const float scale = float(item.window->Scale());
        auto aim = [&](float x, float y, float gain) {
            return Limited({(x - item.position.x) * gain, (y - item.position.y) * gain}, 290 * strength);
        };
        const bool stored = f.motion == Motion::Inventory;
        if (stored) {
            const auto head = player.SpriteRect(*player.object.window);
            const auto base = player.object.window->Bounds();
            const auto& frame = player.object.sprite.CurrentFrame();
            const int top = head.Y + MulDiv(frame.bounds.top, head.Height, frame.image->GetHeight());
            const int headX = base.left + head.X + head.Width / 2;
            float side = player.facing == Facing::West ? 1.f : -1.f;
            const float offset = 19 + f.slot * 20.f;
            if (headX < screen.left + (offset + 8) * scale) side = 1;
            if (headX > screen.right - (offset + 8) * scale) side = -1;
            const float x = (headX - bounds.left) / scale + side * offset;
            const float y = (base.top - bounds.top + top) / scale + 4 + f.lift;
            f.desired = aim(x, y, 14);
        } else if (&item == dragged) {
            f.desired =
                aim((cursor.x - bounds.left) / scale + grab.x, (cursor.y - bounds.top) / scale + grab.y, 7 * strength);
        } else {
            f.desired = {};
        }
        if (!stored && item.powerId.starts_with("statue")) {
            f.desired.x *= .35f;
            f.desired.y *= .35f;
        }
        // Тяга меняет скорость постепенно. После отпускания мыши остаётся выбег.
        const float response = 1 - std::exp(-dt * (stored ? 18.f : dragged == &item ? 1.8f : 1.45f));
        f.velocity.x += (f.desired.x - f.velocity.x) * response;
        f.velocity.y += (f.desired.y - f.velocity.y) * response;
        const Position start = item.position;
        item.position.x += f.velocity.x * dt;
        item.position.y += f.velocity.y * dt;
        LimitGateMotion(item, start);
        if (!stored && dt > 0) CheckImpacts(item, start);
        Constrain(item, screen);
    }
}

void World::RaiseFloatingWindows() const {
    for (const auto& item : objects) {
        if (item.flight && &item != dragged) item.flight->view.Raise();
    }
    hoverView.Raise();
    if (dragged) dragged->flight->view.Raise();
}

void World::DrawPower() const {
    if (!hovered || hovered->flight) hoverView.Hide();
    for (const auto& item : objects) {
        const int size = item.spriteSize * item.window->Scale();
        const HWND owner = item.window->Handle();
        Aura aura{false, &item == hovered, hoverPhase};
        if (!item.flight) {
            if (aura.blue) hoverView.Draw(owner, item.sprite, Center(item), size, 0, aura, true);
            continue;
        }
        auto& f = *item.flight;
        if (f.slot >= 0) {
            aura.red = true;
            aura.blue = f.motion == Motion::Held;
            aura.phase = f.phase;
            if (aura.blue) {
                aura.desired = {f.desired.x / 12, f.desired.y / 12};
                aura.actual = {f.velocity.x / 12, f.velocity.y / 12};
            }
        }
        f.view.Draw(owner, item.sprite, Center(item), size, Lift(item), aura, false,
                    item.captive || item.window->Ground().IsFerry() || !item.powerId.empty());
    }
}

void World::CaptureItems(std::vector<ItemState>& items, const std::string& scene) const {
    std::erase_if(items, [&](const ItemState& item) { return item.scene == scene; });
    for (const auto& item : objects) {
        if (item.powerId.empty()) continue;
        const auto it =
            std::find_if(windows.begin(), windows.end(), [&](const auto& view) { return view.get() == item.window; });
        items.push_back({item.powerId, scene, size_t(it - windows.begin()), item.position,
                         item.flight ? item.flight->slot : -1,
                         item.flight && item.flight->motion == Motion::Inventory});
    }
}

void World::RestoreItem(const ItemState& state, const std::wstring& spritePath, Hitbox hitbox, float damageFactor) {
    Object item{windows.at(state.window).get(), state.position, {}};
    item.powerId = state.id;
    item.damageFactor = damageFactor;
    item.sprite.SetClip(sprites.Load(spritePath));
    item.hitbox = hitbox;
    item.flight = std::make_unique<Flight>();
    item.flight->slot = state.slot;
    item.flight->motion = state.inventory ? Motion::Inventory : Motion::Held;
    item.flight->lift = state.slot >= 0 ? 7.f : 0.f;
    Constrain(item, screen);
    if (state.slot < 0) Land(item);
    objects.push_back(std::move(item));
}

void World::FreeDancers() {
    // Освобождаем только крабов, сохраняя ящики и управление платформой.
    for (auto& item : objects) {
        if (!item.captive || !item.captive->dance) continue;
        if (dragged == &item) StopDrag();
        if (hovered == &item) hovered = nullptr;
        if (lastClick == &item) lastClick = nullptr;
        if (!item.flight) continue;
        if (item.flight->slot >= 0) stats->eyes.at(item.flight->slot) = Eye::Closed;
        item.flight.reset();
        item.captive->held = false;
    }
}

void World::ReleasePower() {
    StopDrag();
    hovered = lastClick = nullptr;
    for (auto& item : objects) {
        if (!item.flight) continue;
        if (VesselOf(&item)) {
            item.flight.reset();
            continue;
        }
        item.flight->slot = -1;
        item.flight->velocity = {};
        item.flight->lift = 0;
        Land(item);
    }
    for (auto& eye : stats->eyes)
        if (eye != Eye::Missing) eye = Eye::Closed;
}

void World::Storm(Position center, float time, float dt) {
    int index = 0;
    for (auto& item : objects) {
        if (item.powerId.empty() || item.captive) continue;
        // Следующий предмет тянется к предыдущему с запаздыванием по фазе.
        const float phase = time * 4.6f - index * 1.12f;
        const float delay = .18f + .055f * index++;
        if (time < delay) break;
        if (!item.flight) item.flight = std::make_unique<Flight>();
        auto& f = *item.flight;
        f.motion = Motion::Held;
        f.lift = 7;
        auto b = item.window->Bounds();
        const float z = float(item.window->Scale());
        const Position start = item.position;
        const float dx = (center.x - b.left) / z + std::cos(phase) * 46 - start.x;
        const float dy = (center.y - b.top) / z + std::sin(phase) * 36 - start.y;
        const float gain = std::min(12.f, 510.f / std::max(1.f, std::hypot(dx, dy)));
        const float pull = 1 - std::exp(-13 * dt);
        f.velocity.x += (gain * dx - f.velocity.x) * pull;
        f.velocity.y += (gain * dy - f.velocity.y) * pull;
        item.position.x += f.velocity.x * dt;
        item.position.y += f.velocity.y * dt;
        LimitGateMotion(item, start);
        Constrain(item, screen);
        CheckImpacts(item, start);
        center = {b.left + z * item.position.x, b.top + z * item.position.y};
    }
}

// Проверяем весь шаг, включая удалённый захват в инвентарь и тягу вознесения.
void World::LimitGateMotion(Object& item, Position start) const {
    if (!CrossesBarrier(*item.window, start, item.position)) return;
    auto& flight = *item.flight;
    const Position slideX{item.position.x,start.y}, slideY{start.x,item.position.y};
    if (!CrossesBarrier(*item.window,start,slideX)) {
        item.position=slideX;
        flight.velocity.y=0;
    } else if (!CrossesBarrier(*item.window,start,slideY)) {
        item.position=slideY;
        flight.velocity.x=0;
    } else {
        item.position=start;
        flight.velocity={};
    }
    if (flight.motion == Motion::Inventory) flight.motion = Motion::Held;
}
