#include "Scene.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <cctype>
#include <string_view>

namespace {
    // Для обычных участков строчная буква задаёт мост, прописная — широкий берег.
    struct Room {
        const char* name;
        char ground;
        const char* paths;
        int enemies;
    };

    constexpr Room atlasRooms[]{
        {"A1", 's', "r", 0},   {"B1", 's', "lu", 1},  {"C1", 's', "", 5},    {"D1", 'd', "ur", 0},
        {"E1", 's', "l", 0},   {"F1", 'd', "", 0},    {"A2", 'g', "", 0},    {"B2", 's', "RUd", 2},
        {"C2", 's', "LU", 2},  {"D2", 'g', "ud", 5},  {"E2", 'd', "", 0},    {"F2", 'd', "u", 0},
        {"A3", 'd', "U", 5},   {"B3", 's', "RD", 2},  {"C3", 's', "LDr", 7}, {"D3", 'g', "lrd", 5},
        {"E3", 'd', "l", 0},   {"F3", 'g', "ud", 5},  {"A4", 'd', "UD", 11}, {"B4", 's', "u", 2},
        {"C4", 'd', "UR", 0},  {"D4", 'd', "LR", 0},  {"E4", 'd', "LUr", 0}, {"F4", 'd', "ld", 0},
        {"A5", 'd', "UD", 9},  {"B5", 's', "rd", 3},  {"C5", 'd', "lUD", 0}, {"D5", 'd', "", 0},
        {"E5", 'd', "UDr", 0}, {"F5", 'd', "l", 0},   {"A6", 'd', "D", 0},   {"B6", 'd', "", 2},
        {"C6", 'd', "RD", 0},  {"D6", 'd', "LRu", 0}, {"E6", 'd', "LD", 0},  {"F6", 'd', "", 0},
        {"A7", 's', "", 5},    {"B7", 's', "", 0},    {"C7", 's', "", 0},    {"D7", 'd', "d", 0},
        {"E7", 's', "", 0},    {"F7", 's', "", 0},    {"A8", 's', "", 6},    {"B8", 's', "", 5},
        {"C8", 's', "", 2},    {"D8", 'd', "", 0},    {"D9", 'd', "", 0},    {"D10", 'd', "", 0},
        {"D11", 'd', "", 0},   {"D12", 'k', "", 0}};

    bool Exists(const std::string& id) {
        return std::any_of(std::begin(atlasRooms), std::end(atlasRooms), [&](auto& room) { return id == room.name; });
    }

    // Все смещения при построении комнаты считаем в тайлах от центра экрана.
    struct RoomBuilder {
        const Room& room;
        const int width, height, scale;
        const int x = (width + TileSize * scale - 1) / (2 * TileSize * scale);
        const int y = (height + TileSize * scale - 1) / (2 * TileSize * scale);
        const std::string id = room.name;
        const int north = id[0] == 'D' ? std::stoi(id.substr(1)) : 0;
        const bool city = id.size() == 2 && id[0] >= 'C' && id[0] <= 'E' && id[1] >= '4' && id[1] <= '6';
        Scene s;
        std::vector<std::string> rows = std::vector<std::string>(2 * y + 1, std::string(2 * x + 1, '.'));
        std::vector<TileObject> objects;
        int cx = 0, cy = 0;
        int ferryX = 0, ferryY = 0;

        int X(float u) const {
            return std::clamp(int(std::lround((u - .5f) * width / (TileSize * scale))), 2 - x, x - 2);
        }

        int Y(float v) const {
            return std::clamp(int(std::lround((v - .5f) * height / (TileSize * scale))), 2 - y, y - 2);
        }

        const int west = X(.38f), east = X(.78f), beach = X(.74f);
        const int road = Y(.44f), south = Y(.69f), cape = X(.91f), tongue = X(.82f);

        Position at(int i, int j) const { return {(x + i + .5f) * TileSize, (y + j + .5f) * TileSize}; }

        void mark(int i, int j, char kind, unsigned bit = 0) { s.marks.push_back({at(i, j), kind, bit}); }

        void fill(int l, int t, int r, int b, char tile) {
            for (int j = t; j <= b; ++j)
                for (int i = l; i <= r; ++i) rows.at(y + j).at(x + i) = tile;
        }

        void clear() { fill(-x, -y, x, y, '.'); }

        void rock(int i, int j) {
            fill(i - 1, j - 1, i + 1, j + 1, 'k');
            fill(i - 2, j, i + 2, j, 'k');
        }

        void addItem(const std::string& key, int i, int j) {
            const auto path = key.starts_with("cargo")    ? L"Sprites/atlas/cargo.png"
                              : key.starts_with("statue") ? L"Sprites/atlas/statue.png"
                                                          : L"Sprites/box/box.png";
            objects.push_back({x + i, y + j, path, BoxBase, false, key});
        }

        void ConnectNeighbours() {
            const int row = std::stoi(id.substr(1));
            for (int side = 0; side < 4; ++side) {
                const char column = char(id[0] + (side == 1) - (side == 0));
                const auto next = column + std::to_string(row + (side == 2) - (side == 3));
                if (Exists(next)) s.exits[side] = next;
            }
        }

        void AddLandmarks() {
            constexpr const char* coins[]{"A1", "B2", "C1", "F1", "B6", "F6", "A3", "A3", "A3"};
            for (int i = 0; i < 9; ++i)
                if (coins[i] == id) {
                    if (id == "A1")
                        mark(X(.69f), Y(.25f), 'c', 1u << i);
                    else if (id == "B2")
                        mark(X(.41f), Y(.79f), 'c', 1u << i);
                    else
                        mark(cx + (id == "A3" ? i - 7 : 0), cy, 'c', 1u << i);
                }
            if (id == "B4") mark(-1, 0, 's', 1);
            if (id == "D6") mark(1, 1, 's', 2);
            if (id == "F3") mark(cx - 1, cy, 'i');
            if (id == "D7") mark(1, 0, 'i');
        }

        void DefaultCoast() {
            const bool sea = id == "D5" || id == "B7" || id == "C7" || id == "E7" || id == "F7";
            for (int j = -1; j <= 1; ++j)
                for (int i = -2; i <= 2; ++i)
                    if ((!sea && (std::abs(i) < 2 || j == 0 || (i == 2 && j == 1 && room.enemies > 5))) || (!i && !j))
                        rows[y + j][x + i] = sea ? 'd' : room.ground;
            // Берега внутри центральной площадки не зависят от длины выходов.
            auto coast = [&](std::initializer_list<std::string_view> pattern) {
                int j = y - int(pattern.size()) / 2;
                for (auto line : pattern) {
                    int i = x - int(line.size()) / 2;
                    for (char tile : line) rows[j][i++] = tile == '#' ? room.ground : tile;
                    ++j;
                }
            };
            if (id == "B4") coast({"..###..", ".#####.", "#######", ".#####.", "..###.."});
            if (id == "B5") coast({".####", "#####", "####."});
            for (char c : std::string_view(room.paths)) {
                const char direction = char(std::tolower(c));
                const int dx = (direction == 'r') - (direction == 'l'), dy = (direction == 'd') - (direction == 'u');
                const int half = std::isupper(c) ? 1 : 0;
                for (int n = 1; n <= (dx ? x : y); ++n)
                    for (int k = -half; k <= half; ++k) {
                        char& cell = rows[y + n * dy + k * dx][x + n * dx + k * dy];
                        if (cell == '.') cell = half ? room.ground : 'd';
                    }
            }
            if (room.ground == 'd')
                for (int j = -1; j <= 1; ++j)
                    for (int i = -2; i <= 2; ++i)
                        if (rows[y + j][x + i] == 'd') rows[y + j][x + i] = 'k';
        }

        void StartingIslands() {
            if (id == "A1") {
                clear();
                cx = X(.15f);
                cy = south;
                fill(-x + 1, cy - 1, X(.38f), y - 1, 's');
                fill(-x + 1, cy - 2, cx + 1, cy - 1, 's');
                fill(X(.38f) + 1, cy, x, cy, 'd');
                rock(X(.69f), Y(.25f));
            }
            if (id == "B1") {
                clear();
                cx = beach;
                cy = south;
                fill(-x, cy, 0, cy, 'd');
                fill(-x + 2, cy - 1, beach - 1, y - 1, 's');
                fill(-x + 3, cy - 2, beach - 2, cy - 1, 's');
                fill(beach, cy, cape, cy, 'd');
                fill(cape, -y, cape, cy, 'd');
            }
            if (id == "A2") {
                clear();
                cx = X(.32f);
                cy = road;
                fill(-x + 1, -y + 2, X(.61f), y - 1, 'g');
                fill(cx - 1, -y + 1, cx + 2, -y + 2, 'g');
                fill(X(.61f) + 1, road, x, road, 'd');
            }
        }

        void Beach() {
            // Четыре части одного пляжа. Внутренний угол каждой четверти заполнен до обоих краёв.
            if (id == "B2" || id == "B3" || id == "C2" || id == "C3") {
                clear();
                const bool left = id[0] == 'B', low = id[1] == '2';
                const int l = left ? beach : -x, r = left ? x : X(.51f);
                const int t = low ? -y : Y(.48f), b = low ? Y(.61f) : y;
                fill(l, t, r, b, 's');
                cx = left ? beach + 1 : -2;
                cy = low ? b - 1 : t + 1;
                if (id == "B2") {
                    fill(-x, road, -x + 1, road, 'd');
                    fill(cape, b + 1, cape, y, 'd');
                    rock(X(.41f), Y(.79f));
                    ferryX = beach * 48 - 46;
                    ferryY = road * 48;
                }
                if (id == "C2") {
                    fill(cape - 1, -y, cape, Y(.32f), 's');
                    ferryX = r * 48 + 46;
                    ferryY = road * 48;
                    cx = r - 1;
                }
                if (id == "C3") {
                    fill(cape - 1, road, cape, y, 's');
                    fill(cape + 1, road, x, road, 'd');
                }
            }
        }

        void GreenIslands() {
            if (id == "D3" || id == "D2" || id == "D1") {
                clear();
                cx = X(.68f);
                if (id == "D3") {
                    cy = road;
                    fill(-x, road, x, road, 'd');
                    fill(cx - 2, cy - 1, cx + 1, cy + 1, 'g');
                    fill(cx, cy + 2, cx, y, 'd');
                } else if (id == "D2") {
                    fill(cx, -y, cx, y, 'd');
                    fill(cx - 2, -2, cx + 1, 2, 'g');
                } else {
                    cy = south;
                    fill(cx, -y, cx, cy, 'd');
                    fill(cx, cy, x, cy, 'd');
                }
            }
            if (id == "E1") {
                clear();
                cx = X(.34f);
                cy = south;
                fill(-x, cy, cx - 2, cy, 'd');
                fill(cx - 1, cy - 1, cx + 1, cy + 1, 's');
                fill(east - 1, -y, east + 1, -y + 1, 'k');
                ferryX = (cx + 1) * 48 + 46;
                ferryY = cy * 48;
            }
        }

        void WaterGates() {
            if (id == "E2") {
                clear();
                cx = east;
                cy = y - 2;
                fill(east - 1, -y, east + 1, -2, 'k');
                fill(east - 1, 2, east + 1, y, 'k');
                fill(east - 3, -y + 1, east, -2, 'k');
                fill(east - 3, 2, east, y - 1, 'k');
                fill(east + 1, 0, x, 0, 'd');
                // В узком месте оставляем воду между двумя параллельными затворами.
                for (int n = 0; n < 2; ++n) {
                    auto p = at(east - 2 + 2 * n, 0);
                    p.x -= 20;
                    s.marks.push_back({p, 'g', 1u << n});
                }
                mark(east - 1, 2, 'b', 1);
                mark(east - 1, -2, 'b', 2);
                rock(std::max(3 - x, X(.16f)), road);
                ferryX = (std::max(3 - x, X(.16f)) + 2) * 48 + 46;
                ferryY = road * 48;
            }
            if (id == "E3") {
                clear();
                cx = east;
                cy = road;
                fill(-x, cy, cx, cy, 'k');
                fill(cx - 1, cy - 1, cx + 1, y, 'k');
            }
        }

        void EasternRoad() {
            if (id == "F2") {
                clear();
                cx = X(.54f);
                cy = 0;
                fill(-x, cy, cx, cy, 'd');
                fill(cx, -y, cx, cy, 'd');
                fill(-x + 1, cy - 1, -x + 2, cy + 1, 'k');
            }
            if (id == "F3" || id == "F4") {
                clear();
                cx = X(.54f);
                if (id == "F3") {
                    fill(cx, -y, cx, y, 'd');
                    fill(cx - 3, -2, cx + 1, 1, 'g');
                } else {
                    fill(-x, 0, cx, 0, 'k');
                    fill(cx, 0, cx, y, 'k');
                }
            }
        }

        void SmallIslands() {
            if (id == "B6" || id == "F6" || id == "C1" || id == "F1") {
                clear();
                cx = X(id == "C1" ? .28f : id == "B6" ? .45f : .52f);
                cy = Y(id == "C1" ? .72f : id == "F1" ? .62f : .32f);
                rock(cx, cy);
            }
            // Узкий песчаный остров пересекает границу. Верхушка служит местом высадки.
            if (id == "C1") {
                fill(tongue - 1, -y, tongue + 1, Y(.34f), 's');
                fill(tongue - 1, Y(.34f) + 1, tongue, Y(.41f), 's');
            }
            if (id == "C2") fill(tongue - 1, y - 1, tongue + 1, y, 's');
            if (id == "A8") {
                clear();
                cx = west;
                cy = Y(.35f);
                fill(cx - 2, cy - 1, cx + 2, cy + 1, 's');
                fill(cx - 1, cy + 2, cx + 1, cy + 2, 's');
            }
            if (id[0] == 'A' && id[1] >= '3' && id[1] <= '6') {
                clear();
                cx = west;
                cy = id == "A6" ? y - 2 : id == "A3" ? -y + 2 : 0;
                fill(cx - 1, id == "A6" ? cy : -y, cx + 1, id == "A3" ? cy + 1 : y, 'k');
            }
        }

        void City() {
            if (!city) return;
            clear();
            // Общие координаты эллипса дают одинаковые срезы на обоих берегах шва.
            for (int j = -y; j <= y; ++j)
                for (int i = -x; i <= x; ++i) {
                    const float u = id[0] - 'D' + i / (2.f * x), v = '5' - id[1] + j / (2.f * y);
                    float r = u * u + v * v * 1.04f;
                    if (r < 1.74f && r > .101f) rows[y + j][x + i] = 'k';
                }
            if (id == "C5") fill(-x, 0, 0, 0, 'd');
            if (id == "E5" || id == "E4") fill(0, 0, x, 0, 'd');
            if (id == "D6") fill(0, -y, 0, 0, 'd');
            if (id == "D5") cx = -x + 1;
            if (id[0] != 'D' && id[1] != '5') {
                cx = id[0] == 'C' ? 2 : -2;
                cy = id[1] == '4' ? -2 : 2;
                fill(cx - 1, cy - 1, cx + 1, cy + 1, 'k');
                if (id == "E4") fill(cx, cy, 0, 0, 'k');
            }
            AddBuildings();
        }

        void AddBuildings() {
            // Оставляем сквозные улицы и свободное место перед лавкой, пирсом и мостами.
            const int seed = id[0] * 17 + id[1] * 31;
            auto stone = [&](int i, int j) { return std::abs(i) < x && std::abs(j) < y && rows[y + j][x + i] == 'k'; };
            for (int j = 1 - y; j < y; j += 3)
                for (int i = 2 - x; i < x - 1; i += 3) {
                    const int style = (seed + (x + i) * 19 + (j + y) * 11 + (x + i) * (y + j) * 7) % 17;
                    const int col = i + style % 2, row = j + (style / 2) % 2;
                    if (!stone(col, row) || std::abs(col) <= 1 || row == 0 ||
                        (std::abs(col - cx) <= 1 && std::abs(row - cy) <= 1))
                        continue;
                    const bool open =
                        stone(col - 1, row) && stone(col + 1, row) && stone(col, row - 1) && stone(col, row + 1);
                    const int kind = !open ? 3 : style < 7 ? 0 : style < 11 ? 1 : style < 13 ? 2 : 3;
                    constexpr const wchar_t* art[]{L"Sprites/port/house.png", L"Sprites/port/stall.png",
                                                   L"Sprites/port/tower.png", L"Sprites/port/lamp.png"};
                    const int size = kind == 3 ? 48 : kind == 1 ? 72 : 96;
                    objects.push_back({x + col,
                                       y + row,
                                       art[kind],
                                       {kind == 3 ? 8.f : size * .63f, size * .24f, 0, size * .23f},
                                       false,
                                       {},
                                       .15f,
                                       size});
                    if (open && kind == 3) {
                        for (int n = -1; n <= 1; ++n) rows[y + row][x + col + n] = 'g';
                        rows[y + row - 1][x + col] = 'g';
                    }
                }
        }

        void VaultAndNorth() {
            if (id == "F5") {
                clear();
                cx = X(.30f);
                fill(-x, 0, cx, 0, 'd');
                fill(cx, -2, cx, 2, 'k');
                const int center = X(.66f);
                for (int i = 0; i < 3; ++i) {
                    const int col = center + 2 * i - 2;
                    fill(col, -2, col, -2, 'k');
                    mark(col, -2, 't', 1u << i);
                }
                fill(center, 1, center, 1, 'k');
                // Мост к тайнику выдвигается, когда на всех трёх плитах стоят статуи.
                s.sealedFloor.emplace(rows);
                fill(cx + 1, 1, center - 1, 1, 'd');
                mark(center, 1, 's', 4);
            }
            if (north == 8) {
                clear();
                const int side = std::max(3, X(.83f));
                fill(-side, -y, -side, 0, 'k');
                fill(side, -y, side, 0, 'k');
                fill(-side, 0, side, 0, 'k');
                fill(0, -2, 0, 0, 'k');
                mark(0, -2, 'i');
            }
            if (north >= 9) {
                clear();
                if (north == 12) {
                    for (int j = -y + 1; j <= y - 1; ++j) {
                        const int reach = std::max(2, x - 2 - std::abs(j) / 2);
                        fill(-reach, j, reach, j, 'k');
                    }
                    cy = y - 2;
                } else {
                    // Обломок плота служит местом восстановления после падения.
                    cx = 2 - x;
                    fill(cx, 0, cx, 0, 'd');
                }
            }
        }

        void Townspeople() {
            if (!city) return;

            struct Resident {
                const char* room;
                const wchar_t* name;
                const wchar_t* line;
            };

            static constexpr Resident residents[]{
                {"C4", L"Грузчик Ян", L"Ума не приложу, кто стащил статую с площади. Я её с места сдвинуть не смог."},
                {"C5", L"Рыбак Тим",
                 L"На западном пляже сети опять порваны. Вчера я видел там такую тушу, что сам чуть за борт не "
                 L"свалился."},
                {"C6", L"Матрос Лев",
                 L"В шторм мы потеряли три бочки и якорь. А у ребят с северного пирса дела ещё хуже."},
                {"D5", L"Лоцман Варя",
                 L"Видишь водоворот в середине гавани? В детстве мы пускали сюда щепки и спорили, чья дольше "
                 L"продержится."},
                {"E4", L"Дозорный Илья",
                 L"Вчера мимо прошли под чёрным парусом. Я поднял тревогу, а колокол-то без языка. Сняли, пока я "
                 L"спал."},
                {"E5", L"Каменщик Рой",
                 L"В хранилище ведёт выдвижной мост. Поставь на плиты все три статуи, и услышишь, как пойдут "
                 L"шестерни."},
                {"E6", L"Юнга Алиса",
                 L"На севере чайки обнаглели. Одну я отогнала пустым ящиком. Так она за подмогой слетала!"}};
            for (const auto& resident : residents)
                if (id == resident.room) {
                    const auto folder = id[0] == 'D' || id == "E6" ? L"Sprites/chandler"
                                        : id[1] == '4'             ? L"Sprites/engineer"
                                                                   : L"Sprites/boatswain";
                    const int offset = id[0] == 'E' ? -1 : 1;
                    s.npcs.push_back({0,
                                      at(cx + offset, cy),
                                      CharacterProfile{folder},
                                      {L"Поговорить", resident.name, {resident.line}}});
                }
        }

        void QuestObjects() {
            if (id == "A2") addItem("cargoA2", cx - 1, cy);
            if (id == "B3") addItem("cargoB3", cx - 1, cy);

            if (id == "B5" || id == "C4" || id == "E3") addItem("statue" + id, cx - 1, cy + 1);
            if (id == "C2" || id == "D4" || id == "D6") {
                CharacterProfile sailor{id == "C2"   ? L"Sprites/boatswain"
                                        : id == "D4" ? L"Sprites/chandler"
                                                     : L"Sprites/engineer"};
                s.npcs.push_back({0, at(cx - 1, cy), sailor, {}});
            }
        }

        CharacterProfile Enemy(int i) const {
            CharacterProfile mob{L"Sprites/slime"};
            mob.enemy = mob.smallEnemy = true;
            mob.maxHealth = 35;
            mob.size = 42;
            mob.hitbox = {13, 6, 0, -3};
            mob.reward = 12;
            int type = (i + id[0] + id[1]) % 4;
            if (id == "B1" || id == "B2")
                type = 0;
            else if (id == "C2" || id == "B3")
                type = i % 2;
            else if (id == "C3" || id == "D2" || id == "D3")
                type = i % 3;
            if (id == "A8") {
                mob.crab = true;
                mob.folder = L"Sprites/atlas";
                mob.attack = 9;
                mob.reward = 21;
            } else if (id == "B4" && !i) {
                mob.giantSlime = mob.NotStaggerable = true;
                mob.size = 144;
                mob.maxHealth = 320;
                mob.hitbox = {48, 18, 0, -9};
                mob.speed = 27;
                mob.recovery = 1.65f;
                mob.smallEnemy = false;
                mob.attack = 28;
                mob.reach = 62;
                mob.reward = 66;
            } else if (type == 1) {
                mob.folder = L"Sprites/maxdog";
                mob.maxHealth = 46;
                mob.attack = 8;
                mob.speed = 64;
                mob.reward = 19;
            } else if (type == 2) {
                mob.folder = L"Sprites/beetle";
                mob.maxHealth = 65;
                mob.speed = 23;
                mob.attack = 13;
                mob.recovery = 2;
                mob.smallEnemy = false;
                mob.reward = 26;
            } else if (type == 3) {
                mob.folder = L"Sprites/bat";
                mob.speed = 78;
                mob.attack = 5;
                mob.reach = 25;
                mob.recovery = .95f;
                mob.reward = 16;
            }
            if ((id == "A4" || id == "A5" || id == "F3") && i % 4 == 0) {
                mob.folder = L"Sprites/raider";
                mob.maxHealth = 84;
                mob.attack = 15;
                mob.reach = 30;
                mob.speed = 51;
                mob.smallEnemy = false;
                mob.reward = 32;
            } else if (id == "A4" && i % 3 == 1) {
                mob.folder = L"Sprites/scorpion";
                mob.maxHealth = 72;
                mob.attack = 12;
                mob.reach = 38;
                mob.speed = 38;
                mob.reward = 27;
            }
            if (id[1] >= '4') mob.reward += 6;
            const bool early = id == "B1" || id == "B2" || id == "C2" || id == "B3" || id == "C3";
            if (!early && !mob.giantSlime) {
                if (id[1] >= '4' || id == "A3")
                    mob.attack = mob.attack * 2 + 4;
                else if (id == "F3")
                    mob.attack += 8;
                else
                    mob.attack += 3;
            }
            mob.reward *= early ? 9 : 10;
            return mob;
        }

        void LandEnemies() {
            if (!room.enemies) return;
            // Расставляем врагов на суше, оставляя проход у места появления героя.
            std::vector<POINT> spots;
            for (int j = 1 - y; j < y; ++j)
                for (int i = 1 - x; i < x; ++i) {
                    char cell = rows[y + j][x + i];
                    if (cell == '.' || cell == 'd' || (i == cx && j == cy)) continue;
                    if (id == "C2" && (i > 0 || (i == cx - 1 && j == cy))) continue;
                    if ((id == "C3" || id == "C1") && i > 0) continue;
                    if (id == "B2" && i < beach) continue;
                    if (id == "B3" && i == cx - 1 && j == cy) continue;
                    spots.push_back({i, j});
                }
            if (id != "B3") {
                const auto pt = spots.at(spots.size() / 2);
                addItem("box" + id, pt.x, pt.y);
                spots.erase(spots.begin() + spots.size() / 2);
            }
            const int count = room.enemies;
            for (int i = 0; i < count; ++i) {
                auto pt = spots.at(i * spots.size() / count);
                if (id == "B4") pt = i == 0 ? POINT{-1, 0} : POINT{2, -1};
                if (id == "C1" && i >= 3) pt = {tongue - 1 + (i - 3), Y(.34f)};
                s.npcs.push_back({0, at(pt.x, pt.y), Enemy(i), {}});
            }
        }

        void SeaEnemies() {
            const int birds = north >= 9 && north <= 11                              ? 6 + (north - 9) * 2
                              : north == 12                                          ? 4
                              : north == 8                                           ? 3
                              : id == "B7" || id == "C7" || id == "E7" || id == "F7" ? 3
                              : id == "D7" || id == "B6" || id == "F6"               ? 2
                                                                                     : 0;
            auto gullProfile = [&](int i) {
                CharacterProfile gull{L"Sprites/gull"};
                gull.enemy = gull.aerial = true;
                gull.maxHealth = 28;
                gull.attack = north >= 9 ? 18 : 12;
                gull.speed = 72 + (i % 3) * 12.f;
                gull.recovery = 1.6f;
                gull.reward = 65;
                return gull;
            };
            for (int i = 0; i < birds; ++i)
                s.npcs.push_back({0, at(X(.13f + .18f * (i % 5)), Y(i % 2 ? .24f : .73f)), gullProfile(i), {}});
            if (north == 12) {
                CharacterProfile captain{L"Sprites/pirate"};
                captain.enemy = captain.boss = captain.NotStaggerable = true;
                captain.maxHealth = 650;
                captain.size = 76;
                captain.attack = 40;
                captain.speed = 68;
                captain.reach = 43;
                captain.recovery = .88f;
                captain.reward = 600;
                s.npcs.push_back({0, at(0, -1), captain, {}});
                // Новые чайки идут после капитана, чтобы не сдвинуть индексы старых сохранений.
                for (int i = 0; i < 3; ++i) {
                    auto gull = gullProfile(i);
                    gull.folder += std::wstring(L"/") + L"XQC"[i] + L".png";
                    s.npcs.push_back({0, at(X(.2f + .3f * i), Y(i == 1 ? .16f : .7f)), gull, {}, true});
                }
            }
            if (north >= 9 || birds) {
                const int num = north >= 9 ? 5 : 2;
                for (int i = 0; i < num; ++i)
                    addItem("wreck" + id + "-" + std::to_string(i), X(.16f + .17f * i), Y(i % 2 ? .68f : .31f));
            }
        }

        void Vessels() {
            if (ferryX) s.windows.push_back({Floor({"f"}), Anchor::Center, Anchor::Center, ferryX, ferryY});
            if (north <= 8) {
                // Резервируем свободную область для каменного судна независимо от формы суши.
                bool found = false;
                for (int j = 2 - y; j < y && !found; ++j)
                    for (int i = 1 - x; i < x && !found; ++i) {
                        if (rows[y + j][x + i] != '.' ||
                            (ferryX && std::abs(i * 48 - ferryX) < 44 && std::abs(j * 48 - ferryY) < 44))
                            continue;
                        s.windows.push_back({Floor({"p"}), Anchor::Center, Anchor::Center, id == "D7" ? -142 : i * 48,
                                             id == "D7" ? 0 : j * 48});
                        found = true;
                    }
                if (!found) throw std::runtime_error("No platform berth in " + id);
            }
            s.dock = {L"Маршрут",
                      L"Паромщик",
                      {L"Дальше буйков течение слишком сильное. Подведу борт к причалу, а дальше пойду пешком."}};
        }

        Scene Build() {
            s.name = id;
            s.radiusX = x;
            s.radiusY = y;
            s.zoom = scale;
            s.flightOnly = north >= 9;
            ConnectNeighbours();
            if (id == "B4" || id == "B5" || id[1] == '7' || id == "B8" || id == "C8") DefaultCoast();
            StartingIslands();
            Beach();
            GreenIslands();
            WaterGates();
            EasternRoad();
            SmallIslands();
            City();
            VaultAndNorth();
            s.playerStart = at(cx, cy);
            AddLandmarks();
            QuestObjects();
            Townspeople();
            LandEnemies();
            SeaEnemies();
            s.windows.push_back({Floor(rows)});
            s.windows.front().objects = std::move(objects);
            Vessels();
            return std::move(s);
        }
    };
} // namespace

void SceneMap::BuildAtlas() {
    const int width = screen.right - screen.left, height = screen.bottom - screen.top;
    const int scale = width >= 1280 && height >= 720 ? 2 : 1;
    for (const auto& room : atlasRooms) {
        auto scene = RoomBuilder{room, width, height, scale}.Build();
        for (const auto& item : scene.windows.front().objects)
            if (!item.powerId.empty()) powers.insert_or_assign(item.powerId, item);
        scenes.insert_or_assign(room.name, std::move(scene));
    }
    // Распределяем целые очки накопительным округлением в порядке карты.
    // Бонусная группа не входит в знаменатель и не нужна для последнего СП.
    auto bonus = [&](const std::string& id) {
        return id == "A7" || id == "A8" || id == "B8" || id == "C8" || scenes.at(id).flightOnly;
    };
    int total = 0;
    for (auto& room : atlasRooms)
        if (!bonus(room.name))
            for (auto& npc : scenes.at(room.name).npcs)
                if (npc.profile.enemy) total += npc.profile.reward;
    int sum = 0;
    for (auto& room : atlasRooms)
        for (auto& npc : scenes.at(room.name).npcs) {
            if (!npc.profile.enemy) continue;
            int& weight = npc.profile.reward;
            const int old = sum;
            if (!bonus(room.name)) sum += weight;
            weight = (old + weight) * MaxExperience / total - old * MaxExperience / total;
        }
    atlas = true;
}
