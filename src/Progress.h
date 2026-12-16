#pragma once

#include "World.h"

#include <filesystem>
#include <algorithm>


enum Perk { Vitality, Power, Haste, Recharge, SecondEye, Stagger, Fortitude, Force,
    Dodge, Capacity, ThirdEye, Grip, TwinEyes, Ascension, PerkCount };

constexpr unsigned Bit(Perk p) { return 1u << p; }

struct Talent {
    const wchar_t* name;
    const wchar_t* description;
    int tier, row, side;
    unsigned requiresMask;
};

inline constexpr Talent Tree[PerkCount]{
    {L"Здоровье +20%", L"Максимум здоровья повышается на 20%.", 1, 0, -1, 0},
    {L"Пси-сила +20%", L"Усиливает тягу и повышает скорость броска.", 1, 0, 1, 0},
    {L"Скорость ходьбы +20%", L"Герой проходит 120 пикселей в секунду.", 1, 1, -1, Bit(Vitality)},
    {L"Быстрая перезарядка", L"Освободи все ячейки для восстановления 80 пси в секунду.", 1, 1, 1, Bit(Power)},
    {L"Вторая ячейка", L"Можно удерживать сразу два объекта.", 1, 2, 0, Bit(Haste) | Bit(Recharge)},
    {L"Ошеломление • 25%", L"Стан на 2 с. Следующий удар снимает стан и наносит +50% урона.", 2, 3, 0, Bit(SecondEye)},
    {L"Здоровье +40", L"Добавляет 40 к текущему и максимальному здоровью.", 2, 4, -1, Bit(Stagger)},
    {L"Пси-сила +40", L"Добавляет 40 единиц силы к тяге и скорости броска.", 2, 4, 1, Bit(Stagger)},
    {L"Уклонение • 20%", L"Шанс полностью избежать урона и отбрасывания.", 2, 5, -1, Bit(Fortitude)},
    {L"Пси-выносливость +50", L"Запас пси-выносливости увеличивается до 150.", 2, 5, 1, Bit(Force)},
    {L"Третья ячейка", L"Можно удерживать сразу три объекта.", 2, 6, 0, Bit(Dodge) | Bit(Capacity)},
    {L"Захват малых врагов", L"Тяни малого врага ЛКМ и бросай его в другие цели. ПКМ отпускает.", 3, 7, 0, Bit(ThirdEye)},
    {L"Ещё две ячейки", L"Можно удерживать сразу пять объектов.", 3, 8, 0, Bit(Grip)},
    {L"Пси-вознесение", L"Удерживай пробел для полёта. Отпусти над сушей.", 3, 9, 0, Bit(TwinEyes)}
};

inline constexpr int MaxPoints = [] {
    int cost = 0;
    for (auto& perk : Tree) cost += perk.tier;
    return cost;
}();

// Первые 60 опыта дают одно СП. Каждый следующий порог дороже на 2.
constexpr int ExperienceFor(int points) { return points * (59 + points); }
inline constexpr int MaxExperience = ExperienceFor(MaxPoints);

inline unsigned CargoBit(const std::string& id) {
    return id=="cargoA2" ? 1u : id=="cargoB3" ? 2u : 0u;
}

struct PlayerStats : Health {
    PlayerStats() = default;
    PlayerStats(int level, int current, int maximum, std::vector<Eye> slots)
        : Health{current, maximum}, level(level), eyes(std::move(slots)) {}
    int level = 1;
    int experience = 0;
    void Gain(int amount) {
        experience = std::min(MaxExperience, experience + amount);
        while (level<=MaxPoints && experience>=ExperienceFor(level)) {
            ++level;
            notice = true;
        }
    }
    unsigned perks = 0;
    unsigned coins = 0, shards = 0, cargo = 0, gates = 0, plates = 0;
    bool defeated = false;
    bool accepted = false, informed = false, repaired = false, pendant = false, arrived = false;
    float psi = 100;
    bool notice = false;
    bool Has(Perk p) const { return (perks & Bit(p)) != 0; }
    bool FerryReady() const { return cargo==3; }
    int MaxPsi() const { return Has(Capacity) ? 150 : 100; }
    float Strength() const { return 1.f + (Has(Power) ? .2f : 0) + (Has(Force) ? .4f : 0); }
    int Points() const {
        int points = std::min(MaxPoints, level - 1);
        for (int i = 0; i < PerkCount; ++i)
            if (Has(Perk(i))) points -= Tree[i].tier;
        return points;
    }
    bool Unlocked(Perk p) const { return (perks & Tree[p].requiresMask) == Tree[p].requiresMask; }
    bool Buy(Perk p);
    bool ValidBuild() const;
    // Длина списка задаёт количество мест. Missing оставляет пустое место в ряду.
    std::vector<Eye> eyes{Eye::Closed};
    bool operator==(const PlayerStats&) const = default;
};

struct ActorState {
    size_t window = 0;
    Position position{};
    Facing facing = Facing::South;
};

struct RoomState {
    std::vector<ActorState> actors;
    std::optional<FerryState> ferry, platform;
};

struct Progress {
    std::string scene;
    PlayerStats stats;
    ActorState player;
    std::vector<ActorState> npcs;
    float patrolTime = 0;
    std::vector<ItemState> items;
    std::unordered_map<std::string, std::vector<int>> npcHealth;
    std::optional<FerryState> ferry, platform;
    Position extent{};
    bool oldAtlas = false;
    bool previousMap = false;
    std::unordered_map<std::string, RoomState> rooms;
};

struct Settings {
    int volume = 60;
    int scale = 0; // Ноль означает автоматический подбор.
    int width = 0;
    int height = 0;
    bool operator==(const Settings&) const = default;
};

class Storage {
public:
    explicit Storage(std::filesystem::path directory);
    std::optional<Progress> LoadGame() const;
    Settings LoadSettings() const;
    bool Save(const Progress& progress) const;
    bool Save(const Settings& settings) const;

private:
    std::filesystem::path directory;
};
