#include "Scene.h"
#include <algorithm>
#include <cmath>

namespace {
    bool Near(Position a, Position b, float radius) {
        return std::hypot(a.x - b.x, a.y - b.y) <= radius;
    }
} // namespace

void World::DrawMarks(Gdiplus::Graphics& g, const GameWindow& window) const {
    if (!archipelago || window.Ground().IsFerry() || !stats) return;
    const int z = window.Scale();
    for (const auto& m : marks) {
        const int x = int(m.at.x) * z, y = int(m.at.y) * z;
        auto rect = [&](int dx, int dy, int w, int h, unsigned color) {
            Gdiplus::SolidBrush brush(Gdiplus::Color(0xff000000u | color));
            g.FillRectangle(&brush, x + dx * z, y + dy * z, w * z, h * z);
        };
        if (m.kind == 'c' && !(stats->coins & m.bit)) {
            rect(-6, -5, 12, 10, 0x793d16);
            rect(-4, -7, 8, 14, 0x793d16);
            rect(-4, -5, 8, 10, 0xffbc22);
            rect(-3, -4, 3, 6, 0xfff69d);
        } else if (m.kind == 's' && !(stats->shards & m.bit) && (m.bit != 4 || stats->plates == 7)) {
            for (int i = -10; i <= 10; ++i) {
                int w = 7 - std::abs(i) * 3 / 5;
                rect(-w, i, w, 1, 0x37b8fc);
                rect(0, i, w, 1, 0xa1faff);
            }
        } else if (m.kind == 't' || m.kind == 'b') {
            rect(-17, -13, 34, 26, 0x282635);
            rect(-15, -11, 30, 22, ((m.kind == 't' ? stats->plates : stats->gates) & m.bit) ? 0x55df95 : 0xba6850);
            rect(-12, -8, 24, 16, 0x50475c);
        } else if (m.kind == 'i') {
            rect(-2, -8, 4, 18, 0x613720);
            rect(-13, -16, 26, 14, 0x864432);
            rect(-10, -13, 20, 3, 0xf4d096);
            rect(-10, -8, 12, 2, 0xf4d096);
        }
    }
}

void SceneMap::CheckQuest() {
    if (!player->Alive()) return;
    const auto& hero = player->object;
    if (stats.pendant) stats.psi = float(stats.MaxPsi());
    unsigned plates = 0;
    for (const auto& m : current->marks) {
        if (hero.window == activeWindows[0] && Near(hero.position, m.at, 22)) {
            if (m.kind == 'c') stats.coins |= m.bit;
            if (m.kind == 's' && (m.bit != 4 || stats.plates == 7)) {
                const bool guarded =
                    std::any_of(npcs.begin(), npcs.end(), [](auto* npc) { return npc->giantSlime && npc->Alive(); });
                if (!guarded) stats.shards |= m.bit;
            }
        }
        if (m.kind != 'b' && m.kind != 't') continue;
        for (const auto& item : world.objects) {
            if (item.flight || item.window != activeWindows[0] || !Near(item.position, m.at, 21)) continue;
            if (m.kind == 'b' && stats.FerryReady() && item.powerId.starts_with("box")) stats.gates |= m.bit;
            if (m.kind == 't' && item.powerId.starts_with("statue")) plates |= m.bit;
        }
    }
    if (current->sealedFloor && stats.plates != 7) {
        stats.plates = plates;
        if (plates == 7) Restore(Snapshot());
    }
}

const Dialogue* SceneMap::QuestTalk(bool activate) const {
    const auto& hero = player->object;
    if (hero.window != activeWindows[0]) return nullptr;
    auto& q = *world.stats;
    const auto& id = current->name;
    auto say = [&](const wchar_t* action, const wchar_t* name, const wchar_t* line) {
        prompt = {action, name, {line}};
        return &prompt;
    };
    auto talk = [&](const wchar_t* action, const wchar_t* name, std::vector<std::wstring> lines) {
        prompt = {action, name, std::move(lines)};
        return &prompt;
    };
    if (!npcs.empty() && !npcs.front()->enemy && Near(hero.position, npcs.front()->object.position, 60)) {
        const auto& local = current->npcs.front().dialogue;
        if (!local.lines.empty()) return &local;
        if (id == "C2") {
            if (!q.accepted) {
                if (activate) q.accepted = true;
                return talk(
                    L"Окликнуть боцмана", L"Боцман Егор",
                    {L"На восток держишь путь? Я свой паром пока с цепи не сниму. Сначала надо вернуть груз.",
                     L"Шторм смыл за борт два ящика с лекарствами. Узнаешь их по белому кресту.",
                     L"Один прибило к зелёному берегу за западной переправой. Другой ищи на северо-западе этой отмели.",
                     L"Западный паром на ходу. Принеси оба ящика, и я отдам ключ от своего. Можешь носить по одному."});
            }
            if (q.FerryReady())
                return talk(L"Спросить дорогу", L"Боцман Егор",
                            {L"Ключ у тебя. Только за буйки не ходи, там течение утащит.",
                             L"Держись восточного берега. Высадись на длинной косе, а там иди на север, до моста.",
                             L"У городских ворот две решётки. Положи на каждую плиту по ящику. Подойдут и пустые."});
            if (CargoHere()) return say(L"Отдать груз", L"Боцман Егор", L"Давай сюда, я приму.");
            return talk(L"Спросить о грузе", L"Боцман Егор",
                        {(q.cargo & 1) ? L"Остался северный ящик. Иди вдоль песка на север, а потом поверни на запад."
                         : (q.cargo & 2)
                             ? L"Остался западный. За проливом пройди по причалу до самого зелёного берега."
                             : L"Ищи белые кресты. Один ящик за западной переправой, другой на северо-западе отмели.",
                         L"Можешь положить груз у моих ног. Я уж сам отнесу его в лазарет."});
        }
        if (id == "D4") {
            if (!q.informed) {
                if (activate) q.informed = true;
                return talk(
                    L"Спросить о пиратах", L"Лавочница Марта",
                    {L"С чёрными парусами? Ещё бы не помнить. Забрали весь мой канат, а заплатили дыркой в прилавке.",
                     L"Они ушли на север. Ступай на ту сторону города, к механику. У него там быстроходная платформа.",
                     L"А увидишь в море золотые монеты, подбирай. За девять штук отдам подвеску Грандмастера."});
            }
            if (q.pendant)
                return say(L"О подвеске", L"Марта",
                           L"Не снимай её в полёте. Над северной протокой и чайкам негде передохнуть.");
            if (q.coins != 511)
                return talk(L"Заглянуть в лавку", L"Марта",
                            {L"За подвеску прошу девять золотых. Она возвращает силы прямо в полёте.",
                             L"Три монеты лежат в конце старой дамбы на западе. За остальными придётся обойти каменные "
                             L"островки."});
            if (activate) q.pendant = true;
            return talk(
                L"Обменять девять монет", L"Марта",
                {L"Восемь… Девять. Всё верно. Держи подвеску, я слово помню.",
                 L"Научишься подниматься в воздух — взлетай с северного пирса. Подвески хватит до самого укрытия."});
        }
        if (q.repaired) return nullptr;
        return talk(
            L"Спросить о платформе", L"Механик Савва",
            {L"Платформа у северного пирса цела. А вот кристалл в двигателе от удара молнии разлетелся на три части.",
             L"Одна упала тут, на мостовую. Вторую утащила здоровенная тварь на песчаный остров к западу от города.",
             L"Третью я запер в восточном тайнике. Верни на плиты три каменные статуи, и он откроется.",
             L"Ищи их у западного пляжа, на юго-западе города и у южных ворот. Потом вставь осколки в двигатель."});
    }
    for (const auto& m : current->marks)
        if (m.kind == 'i' && Near(hero.position, m.at, 60)) {
            if (id == "F3")
                return say(L"Прочесть", L"Дорожный столб",
                           L"Добро пожаловать в величайший город Северного архипелага! На развилке держитесь левее.");
            if (id == "D8") {
                if (activate) q.arrived = true;
                return say(L"Осмотреть ворота", L"Паромщик",
                           L"На камне свежая смола, а вон там след от волочившегося ящика. Они прошли здесь.");
            }
            if (q.repaired) return nullptr;
            if (q.shards != 7)
                return say(
                    L"Осмотреть двигатель", L"Паромщик",
                    L"В гнезде осталась кристальная крошка. Спрошу у механика на северной площади, что тут стряслось.");
            if (activate) q.repaired = true;
            return talk(L"Собрать кристалл", L"Паромщик",
                        {L"Последний осколок встал на место. Палуба дрогнула… Работает!",
                         L"Чтобы отплыть, зайду на палубу и потяну кристаллы мышью. А вот между скалами на севере "
                         L"платформа не пройдёт. Туда только по воздуху."});
        }
    return nullptr;
}

unsigned SceneMap::CargoHere() const {
    unsigned result = 0;
    for (const auto& item : world.objects) {
        const unsigned bit = CargoBit(item.powerId);
        if (!bit) continue;
        if ((item.flight && item.flight->motion == Motion::Inventory) ||
            (item.window == npcs.front()->object.window && Near(item.position, npcs.front()->object.position, 62)))
            result |= bit;
    }
    return result & ~stats.cargo;
}

const Dialogue* SceneMap::Interact() {
    if (!current->radiusX || inAir || !player->Alive()) return Nearby();
    if (current->name == "C2" && stats.accepted && player->object.window == activeWindows[0] &&
        Near(player->object.position, npcs.front()->object.position, 60)) {
        if (unsigned delivery = CargoHere()) {
            // Пересоздаём сцену из снимка, чтобы при удалении груза не оставить ссылок на предметы в очереди.
            world.StopDrag();
            auto state = Snapshot();
            state.stats.cargo |= delivery;
            std::erase_if(state.items, [&](const ItemState& item) {
                if (!(CargoBit(item.id) & delivery)) return false;
                if (item.slot >= 0) state.stats.eyes.at(item.slot) = Eye::Closed;
                return true;
            });
            Restore(state);
            prompt = {L"Отдать груз", L"Боцман Егор", {}};
            if (stats.FerryReady())
                prompt.lines = {L"Оба на месте, и внутри сухо. Лекарь сегодня наконец выспится.",
                                L"Держи ключ от моего парома. Переправься на восточную косу и иди на север к мосту."};
            else
                prompt.lines = {L"Печать цела. Спасибо, дружище. Теперь бы ещё второй отыскать.",
                                (delivery & 1) ? L"Проверь северо-западный край этой отмели."
                                               : L"Проверь зелёный берег за западным проливом."};
            return &prompt;
        }
    }
    if (auto* talk = QuestTalk(true)) return talk;
    return Nearby();
}

void World::BuildBarriers() {
    barriers.clear();
    const auto& floor = windows.front()->Ground();
    for (const auto& mark : marks) {
        if (mark.kind == 'g') barriers.push_back({{mark.at.x, mark.at.y - 72}, {mark.at.x, mark.at.y + 72}, mark.bit});
        if (mark.kind != 'b') continue;
        // От плиты идём к внешнему краю экрана. Повторяем ступеньки настоящего берега.
        const int row = int(mark.at.y) / TileSize;
        const int step = mark.bit == 1 ? 1 : -1;
        const int door = int(mark.at.x) / TileSize - 2;
        auto stone = [&](int i, int j) { return floor.At(i, j) == FloorTile::Stone; };
        for (int j = row; j >= 0 && j < floor.Rows(); j += step) {
            int first = int(mark.at.x) / TileSize;
            while (stone(first - 1, j)) --first;
            for (int i = first; stone(i, j); ++i) {
                float x = float(i * TileSize), y = float(j * TileSize);
                for (int side : {-1, 1}) {
                    float edge = x + (side == 1 ? TileSize : 0);
                    if (!stone(i + side, j)) barriers.push_back({{edge, y}, {edge, y + TileSize}});
                    if (j + side < 0 || j + side >= floor.Rows() || stone(i, j + side)) continue;
                    float line = y + (side == 1 ? TileSize : 0);
                    barriers.push_back({{x, line}, {x + TileSize, line}, i == door && row == j ? mark.bit : 0});
                }
            }
        }
    }
}

bool World::CrossesBarrier(const GameWindow& window, Position from, Position to) const {
    if (barriers.empty()) return false;
    const auto base = windows.front()->Bounds(), local = window.Bounds();
    const float z = float(window.Scale());
    const Position offset{(local.left - base.left) / z, (local.top - base.top) / z};
    for (const auto& wall : barriers) {
        if (wall.bit & openLocks) continue;
        bool vertical = wall.start.x == wall.end.x;
        const float delta = vertical ? to.x - from.x : to.y - from.y;
        if (!delta) continue;
        const float t = (vertical ? wall.start.x - from.x - offset.x : wall.start.y - from.y - offset.y) / delta;
        if (t <= 0 || t > 1) continue;
        const float along =
            vertical ? from.y + offset.y + t * (to.y - from.y) : from.x + offset.x + t * (to.x - from.x);
        if (vertical ? along >= wall.start.y && along <= wall.end.y : along >= wall.start.x && along <= wall.end.x)
            return true;
    }
    return false;
}

void SceneMap::UpdateGates(float dt) {
    if (world.barriers.empty()) return;
    auto* ground = activeWindows.front();
    if (!IsWindowVisible(ground->Handle())) return;
    if (world.openLocks == stats.gates && gateView.Visible()) return;
    // Обе двери одной плиты получают один и тот же кадр и открываются одновременно.
    const SpriteFrame* doors[3]{&world.sprites.Load(L"Sprites/door/wall.png").front()};
    for (unsigned bit : {1u, 2u}) {
        if ((stats.gates & bit) && !(world.openLocks & bit)) {
            auto& elapsed = gateTime[bit - 1];
            elapsed += dt;
            float time = elapsed;
            for (auto& frame : world.sprites.Load(L"Sprites/door/opening.gif")) {
                if (time < frame.duration) {
                    doors[bit] = &frame;
                    break;
                }
                time -= frame.duration;
            }
            if (!doors[bit]) world.openLocks |= bit;
        }
        if (!doors[bit])
            doors[bit] =
                &world.sprites.Load((world.openLocks & bit) ? L"Sprites/door/opened.png" : L"Sprites/door/closed.png")
                     .front();
    }
    const int z = ground->Scale();
    const auto b = ground->Bounds();
    RECT box{LONG_MAX, LONG_MAX, LONG_MIN, LONG_MIN};
    for (auto& wall : world.barriers) {
        box.left = std::min(box.left, long(wall.start.x));
        box.top = std::min(box.top, long(wall.start.y));
        box.right = std::max(box.right, long(wall.end.x));
        box.bottom = std::max(box.bottom, long(wall.end.y));
    }
    InflateRect(&box, 12, 12);
    gateView.Overlay(ground->Handle(), {b.left + box.left * z, b.top + box.top * z},
                     {(box.right - box.left) * z, (box.bottom - box.top) * z}, [&](Gdiplus::Graphics& g) {
                         for (const auto& wall : world.barriers) {
                             auto state = g.Save();
                             g.TranslateTransform((wall.start.x - box.left) * z, (wall.start.y - box.top) * z);
                             if (wall.start.x == wall.end.x) g.RotateTransform(90);
                             int length = int(wall.end.x - wall.start.x + wall.end.y - wall.start.y);
                             g.DrawImage(doors[wall.bit]->image.get(), Gdiplus::Rect(0, -12 * z, length * z, 24 * z), 0,
                                         12, 48, 24, Gdiplus::UnitPixel);
                             g.Restore(state);
                         }
                     });
}

void SceneMap::DeveloperMenu() {
    world.StopDrag();
    HMENU menu = CreatePopupMenu();
    if (testing) AppendMenuW(menu, MF_STRING, 50, L"Вернуться к обычной игре");
    const wchar_t* stages[]{L"Старт", L"Получить задание",  L"Сдать оба ящика", L"Ворота открыты",
                            L"Город", L"Поиск статуй",      L"Тайник",          L"Ремонт",
                            L"Лавка", L"Вознесение",        L"Северный проход", L"Пролив",
                            L"Стая",  L"Последний перелёт", L"Капитан"};
    const char* ids[]{"A1", "C2", "C2", "F3", "D4", "B5", "F5", "D7", "D4", "D7", "D8", "D9", "D10", "D11", "D12"};
    for (int i = 0; i < 15; ++i) AppendMenuW(menu, MF_STRING, i + 1, stages[i]);
    HMENU grid = CreatePopupMenu();
    std::vector<std::string> names;
    for (const auto& [id, room] : scenes)
        if (room.radiusX) names.push_back(id);
    std::sort(names.begin(), names.end());
    for (size_t i = 0; i < names.size(); ++i)
        AppendMenuA(grid, MF_STRING | (i % 8 ? 0 : MF_MENUBARBREAK), 100 + i, names[i].c_str());
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(grid), L"Любая сцена • все способности");
    POINT p{};
    GetCursorPos(&p);
    const int choice =
        TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY, p.x, p.y, 0, player->object.window->Handle(), nullptr);
    DestroyMenu(menu);
    if (!choice) return;
    if (choice == 50 && returnPoint) {
        Restore(*returnPoint);
        returnPoint.reset();
        testing = false;
        SetForegroundWindow(player->object.window->Handle());
        return;
    }
    if (!testing) returnPoint = Snapshot();
    const int stage = choice >= 100 ? 11 : choice - 1;
    testing = true;
    Start(choice >= 100 ? names.at(choice - 100) : std::string(ids[stage]));
    if (stage >= 2) {
        stats.Gain(MaxExperience);
        stats.notice = false;
        for (int i = 0; i < PerkCount; ++i) stats.Buy(Perk(i));
        stats.accepted = true;
        if (stage >= 3) stats.cargo = 3;
    }
    if (stage >= 3) stats.gates = 3;
    if (stage >= 5) stats.informed = true;
    if (stage >= 6) stats.plates = 7;
    if (stage >= 7) stats.shards = 7;
    if (stage >= 8) stats.coins = 511;
    if (stage >= 9) stats.repaired = stats.pendant = true;
    if (stage >= 11) stats.arrived = true;
    if (stage == 2) {
        for (int i = 0; i < 2; ++i) {
            const std::string key = i ? "cargoB3" : "cargoA2";
            stats.eyes[i] = Eye::Open;
            world.RestoreItem({key, current->name, 0, player->object.position, i, true}, powers.at(key).sprite, BoxBase,
                              .15f);
        }
    }
    if (stage >= 3) {
        auto snapshot = Snapshot();
        std::erase_if(snapshot.items, [](const ItemState& item) { return CargoBit(item.id) != 0; });
        Restore(snapshot);
    }
    SetForegroundWindow(player->object.window->Handle());
}

Dialogue SceneMap::Journal() const {
    Dialogue log{L"Журнал", L"Северный архипелаг", {}};
    auto& pages = log.lines;
    if (stats.defeated)
        pages.push_back(L"Капитан повержен. Груз цел. Пора везти его домой.");
    else if (!stats.accepted) {
        pages.push_back(
            L"Перейти мост на восток, затем идти на север. На восточном берегу большой отмели меня ждёт боцман.");
    } else if (!stats.FerryReady()) {
        log.speaker = L"Лекарства для лазарета";
        pages.push_back(stats.cargo ? L"Один ящик уже у Егора. Отнести ему оставшийся ящик с белым крестом."
                                    : L"Вернуть боцману Егору два ящика с белым крестом. Он ждёт у восточного парома и "
                                      L"принимает груз по одному.");
        if (!(stats.cargo & 1))
            pages.push_back(L"Западная переправа. Перейти с парома на причал и пройти на запад до зелёного берега.");
        if (!(stats.cargo & 2))
            pages.push_back(L"Северная отмель. Пройти вдоль пляжа на север и проверить его западный край.");
        pages.push_back(L"Если не хватает сил на ящик и паром сразу, оставить ящик на причале. Переправиться, "
                        L"отпустить кристалл и притянуть груз с другого берега.");
    } else if (stats.gates != 3) {
        log.speaker = L"Дорога в город";
        pages.push_back(
            L"Ключ от восточного парома у меня. От боцмана переправиться на восточную косу и идти на север к мосту.");
        pages.push_back(L"Открыть две решётки. На каждую плиту поставить обычный деревянный ящик.");
        if (!(stats.gates & 2))
            pages.push_back(L"Северная плита у каменной дороги за зелёным островом. От развилки идти на восток.");
        if (!(stats.gates & 1))
            pages.push_back(
                L"Южная плита в проливе. От развилки идти на юг до причала и переправиться на северный берег.");
    } else if (!stats.informed)
        pages.push_back(L"Пройти через ворота и свернуть на запад. Расспросить о пиратах лавочницу на южной площади.");
    else if (!stats.repaired) {
        log.speaker = L"Разбитый двигатель";
        if (!(stats.shards & 1))
            pages.push_back(L"Обыскать песчаный остров к западу от города. Там видели крупную тварь с осколком.");
        if (!(stats.shards & 2))
            pages.push_back(L"Заглянуть на северную площадь. Один осколок упал рядом с мастерской Саввы.");
        if (!(stats.shards & 4))
            pages.push_back(stats.plates == 7 ? L"Забрать осколок из открытого восточного тайника."
                                              : L"Поставить на плиты восточного тайника три статуи. Искать на западном "
                                                L"пляже, на юго-западе города и у южных ворот.");
        pages.push_back(L"Собрать кристалл на северном пирсе. Механик Савва подскажет дорогу.");
    } else if (!stats.pendant)
        pages.push_back(L"Обменять девять золотых у Марты на подвеску Грандмастера. Искать монеты на каменных "
                        L"островках и в конце западной дамбы.");
    else if (!stats.arrived)
        pages.push_back(L"Плыть на север до каменной бухты. Над стеной подняться в воздух, удерживая пробел.");
    else
        pages.push_back(L"Лететь на север до укрытия капитана. Направлять обломки мышью в чаек. Отпускать пробел "
                        L"только над сушей.");
    return log;
}
