#include "Scene.h"

void CreateScenes(SceneMap& map) {
    // Точка — пустота, g — трава, s — песок, d — причал, w — вода.
    // Острова привязаны к противоположным краям монитора и не зависят от его ширины.
    CharacterProfile dog{L"Sprites/maxdog"};
    dog.hitbox = {14, 6, 0, -4};
    const Dialogue dock{L"Осмотреть паром", L"Паромщик", {
        L"Подведи паром бортом к причалу. На палубу можно шагнуть прямо с берега.",
        L"Зажми левую кнопку мыши на кристалле и тяни его туда, куда хочешь плыть.",
        L"Кристалл занимает один глаз. Нажми на него правой кнопкой мыши, чтобы освободить глаз."
    }};
    CharacterProfile slime{L"Sprites/slime"};
    slime.enemy = slime.smallEnemy = true;
    slime.maxHealth = 35;
    slime.hitbox = {13, 6, 0, -3};
    Scene farm;
    farm.name = "Farm Island";
    farm.windows = {
        {Floor({".ggg.", "gggg.", "gsgdd", ".ss.."}), Anchor::Start, Anchor::Center,
            0, 0, false, {{2, 1, L"Sprites/box/box.png", BoxBase, false, "farm-crate"}}},
        {Floor({"..ss.", ".sggg", "ddggg", "..ss."}), Anchor::End, Anchor::Center},
        {Floor({"f"}), Anchor::Start, Anchor::Center, 240, 24},
        {Floor({"p"}), Anchor::End, Anchor::Center, 192, -24}
    };
    farm.playerStart = {120, 120};
    farm.dock = dock;
    farm.npcs = {{1, {168, 120}, dog, {L"Поговорить с Максом", L"Макс",
        {L"Гав! Гав!", L"Макс тянет тебя за рукав и смотрит в сторону пиратской бухты."}}}};
    farm.npcs.push_back({0, {60, 75}, slime, {}});
    farm.exits[static_cast<size_t>(Edge::Left)] = "Pirate Cove";
    farm.exits[static_cast<size_t>(Edge::Right)] = "Pirate Cove";
    map.Add(std::move(farm));

    Scene pirates;
    pirates.name = "Pirate Cove";
    pirates.windows = {
        {Floor({".ss..", "ssddd", "wwwdd", ".ww.."}), Anchor::Start, Anchor::Center},
        {Floor({".ggg.", "gggss", ".ggss", "..dd."}), Anchor::End, Anchor::Center,
            0, 0, false, {{3, 1, L"Sprites/box/box.png", BoxBase, false, "cove-crate"}}},
        {Floor({"f"}), Anchor::Start, Anchor::Center, 240, -24},
        {Floor({"p"}), Anchor::End, Anchor::Center, 240, -24}
    };
    pirates.playerWindow = 1;
    pirates.playerStart = {168, 72};
    pirates.dock = dock;
    pirates.npcs = {{1, {120, 120}, dog, {L"Поговорить с Максом", L"Макс",
        {L"Р-р-р…", L"Макс обнюхивает следы на песке. Они ведут к воде."}}}};
    pirates.npcs.push_back({0, {52, 70}, slime, {}});
    pirates.npcs.push_back({1, {74, 72}, slime, {}});
    pirates.exits[static_cast<size_t>(Edge::Left)] = "Farm Island";
    pirates.exits[static_cast<size_t>(Edge::Right)] = "Farm Island";
    map.Add(std::move(pirates));
}
