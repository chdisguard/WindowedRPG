#include "Progress.h"

#include <cmath>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace {
    bool WriteFileSafely(const std::filesystem::path& path, const std::string& data) {
        std::error_code error;
        std::filesystem::create_directories(path.parent_path(), error);
        if (error) {
            return false;
        }
        // Старое сохранение заменяем только после успешной записи всего файла.
        auto temporary = path;
        temporary += L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
        std::ofstream out(temporary, std::ios::binary);
        out << data;
        out.close();
        if (out && MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            return true;
        }
        std::filesystem::remove(temporary, error);
        return false;
    }

    bool ReadActor(std::istream& in, ActorState& actor) {
        int facing;
        if (!(in >> actor.window >> actor.position.x >> actor.position.y >> facing) ||
            !std::isfinite(actor.position.x) || !std::isfinite(actor.position.y) || facing < 0 || facing > 3) {
            return false;
        }
        actor.facing = static_cast<Facing>(facing);
        return true;
    }

    bool ReadVessel(std::istream& in, std::optional<FerryState>& vessel) {
        bool present;
        if (!(in >> present)) return false;
        if (!present) return true;
        auto& f = vessel.emplace();
        return (in >> f.fraction.x >> f.fraction.y >> f.slot) && f.slot >= -1 && f.fraction.x >= 0 &&
               f.fraction.x <= 1 && f.fraction.y >= 0 && f.fraction.y <= 1;
    }

    void WriteVessel(std::ostream& out, const std::optional<FerryState>& vessel) {
        out << vessel.has_value();
        if (vessel) out << ' ' << vessel->fraction.x << ' ' << vessel->fraction.y << ' ' << vessel->slot;
        out << '\n';
    }

    void WriteActor(std::ostream& out, const ActorState& actor) {
        out << actor.window << ' ' << actor.position.x << ' ' << actor.position.y << ' '
            << static_cast<int>(actor.facing) << '\n';
    }
} // namespace

bool PlayerStats::Buy(Perk p) {
    if (p < 0 || p >= PerkCount || Has(p) || !Unlocked(p) || Points() < Tree[p].tier) return false;
    perks |= Bit(p);
    const int bonus = p == Vitality ? std::lround(maxHealth * .2f) : p == Fortitude ? 40 : 0;
    maxHealth += bonus;
    if (health > 0) health += bonus;
    if (p == Capacity) psi += 50;
    if (p == SecondEye || p == ThirdEye || p == TwinEyes) eyes.insert(eyes.end(), p == TwinEyes ? 2 : 1, Eye::Closed);
    return true;
}

bool PlayerStats::ValidBuild() const {
    if (perks >= Bit(PerkCount) || Points() < 0 || !(psi >= 0 && psi <= MaxPsi())) return false;
    for (int i = 0; i < PerkCount; ++i)
        if (Has(Perk(i)) && !Unlocked(Perk(i))) return false;
    return perks == 0 || eyes.size() >= size_t(1 + Has(SecondEye) + Has(ThirdEye) + 2 * Has(TwinEyes));
}

Storage::Storage(std::filesystem::path directory) : directory(std::move(directory)) {}

bool Storage::Save(const Progress& progress) const {
    std::ostringstream out;
    out << std::setprecision(std::numeric_limits<float>::max_digits10);
    out << "FERRY9 " << std::quoted(progress.scene) << '\n';
    WriteActor(out, progress.player);
    const auto& stats = progress.stats;
    out << stats.level << ' ' << stats.health << ' ' << stats.maxHealth << ' ' << stats.eyes.size();
    for (Eye eye : stats.eyes) {
        out << ' ' << static_cast<int>(eye);
    }
    out << '\n' << progress.patrolTime << ' ' << progress.npcs.size() << '\n';
    for (const auto& npc : progress.npcs) {
        WriteActor(out, npc);
    }
    out << progress.items.size() << '\n';
    for (const auto& item : progress.items) {
        out << std::quoted(item.id) << ' ' << std::quoted(item.scene) << ' ' << item.window << ' ' << item.position.x
            << ' ' << item.position.y << ' ' << item.slot << ' ' << item.inventory << '\n';
    }
    out << progress.npcHealth.size() << '\n';
    for (const auto& [name, values] : progress.npcHealth) {
        out << std::quoted(name) << ' ' << values.size();
        for (int hp : values) out << ' ' << hp;
        out << '\n';
    }
    WriteVessel(out, progress.ferry);
    out << stats.perks << ' ' << stats.psi << ' ' << stats.notice << '\n';
    WriteVessel(out, progress.platform);
    out << stats.coins << ' ' << stats.shards << ' ' << stats.cargo << ' ' << stats.gates << ' ' << stats.plates << ' '
        << stats.accepted << ' ' << stats.informed << ' ' << stats.repaired << ' ' << stats.pendant << ' '
        << stats.arrived << ' ' << progress.extent.x << ' ' << progress.extent.y << ' ' << stats.experience << '\n';
    out << stats.defeated << ' ' << progress.rooms.size() << '\n';
    for (const auto& [id, room] : progress.rooms) {
        out << std::quoted(id) << ' ' << room.actors.size() << '\n';
        for (const auto& actor : room.actors) WriteActor(out, actor);
        WriteVessel(out, room.ferry);
        WriteVessel(out, room.platform);
    }
    return WriteFileSafely(directory / "progress.sav", out.str());
}

std::optional<Progress> Storage::LoadGame() const {
    std::ifstream in(directory / "progress.sav");
    Progress progress;
    auto& stats = progress.stats;
    std::string version;
    size_t eyes, count;
    if (!(in >> version >> std::quoted(progress.scene)) ||
        (version != "FERRY1" && version != "FERRY2" && version != "FERRY3" && version != "FERRY4" &&
         version != "FERRY5" && version != "FERRY6" && version != "FERRY7" && version != "FERRY8" &&
         version != "FERRY9") ||
        !ReadActor(in, progress.player) || !(in >> stats.level >> stats.health >> stats.maxHealth >> eyes) ||
        stats.level < 1 || stats.level > 10000000 || stats.maxHealth > 10000000 || stats.maxHealth < 1 ||
        stats.health < 0 || stats.health > stats.maxHealth || eyes > 256) {
        return std::nullopt;
    }
    stats.eyes.resize(eyes);
    for (auto& eye : stats.eyes) {
        int value;
        if (!(in >> value) || value < 0 || value > 2) {
            return std::nullopt;
        }
        eye = static_cast<Eye>(value);
    }
    if (!(in >> progress.patrolTime >> count) || !std::isfinite(progress.patrolTime) || count > 10000) {
        return std::nullopt;
    }
    progress.npcs.resize(count);
    for (auto& npc : progress.npcs) {
        if (!ReadActor(in, npc)) {
            return std::nullopt;
        }
    }
    if (version == "FERRY1") {
        // В первой версии глаза были декоративными и не ссылались на предметы.
        stats.eyes = {Eye::Closed};
    } else {
        if (!(in >> count) || count > 10000) return std::nullopt;
        progress.items.resize(count);
        for (auto& item : progress.items) {
            if (!(in >> std::quoted(item.id) >> std::quoted(item.scene) >> item.window >> item.position.x >>
                  item.position.y >> item.slot >> item.inventory) ||
                !(std::abs(item.position.x) < 100000 && std::abs(item.position.y) < 100000))
                return std::nullopt;
        }
    }
    if (version >= "FERRY3") {
        if (!(in >> count) || count > 10000) return std::nullopt;
        for (size_t i = 0; i < count; ++i) {
            std::string name;
            size_t actors;
            if (!(in >> std::quoted(name) >> actors) || actors > 10000 || progress.npcHealth.contains(name))
                return std::nullopt;
            auto& values = progress.npcHealth[name];
            values.resize(actors);
            for (int& hp : values)
                if (!(in >> hp) || hp < 0) return std::nullopt;
        }
    }
    if (version >= "FERRY4" && !ReadVessel(in, progress.ferry)) return std::nullopt;
    if (version >= "FERRY5" && (!(in >> stats.perks >> stats.psi >> stats.notice) || !stats.ValidBuild() ||
                                !ReadVessel(in, progress.platform)))
        return std::nullopt;
    if (version >= "FERRY6" &&
        (!(in >> stats.coins >> stats.shards >> stats.cargo >> stats.gates >> stats.plates >> stats.accepted >>
           stats.informed >> stats.repaired >> stats.pendant >> stats.arrived >> progress.extent.x >>
           progress.extent.y) ||
         !(progress.extent.x >= 0 && progress.extent.x < 100000 && progress.extent.y >= 0 &&
           progress.extent.y < 100000) ||
         stats.coins > 511 || stats.shards > 7 || stats.cargo > 3 || stats.gates > 3 || stats.plates > 7))
        return std::nullopt;
    progress.oldAtlas = version < "FERRY7";
    if (progress.oldAtlas) {
        stats.level = std::min(stats.level, MaxPoints + 1);
        stats.experience = ExperienceFor(stats.level - 1);
    } else if (!(in >> stats.experience) || stats.experience < 0 || stats.experience > MaxExperience)
        return std::nullopt;
    if (version < "FERRY8" && progress.scene.size() == 2) {
        // До появления боцмана груз тратили на ворота. Не запираем игрока на дальнем берегу.
        const bool beyond = progress.scene[0] > 'C' || progress.scene[1] > '3' || progress.scene == "C1" ||
                            (progress.scene == "C2" && progress.player.window != 0) || stats.gates || stats.informed ||
                            stats.repaired || (progress.scene == "C2" && progress.ferry && progress.ferry->slot >= 0);
        stats.cargo = beyond ? 3 : 0;
        stats.accepted |= beyond;
        std::erase_if(progress.items, [&](const ItemState& item) {
            if (!item.id.starts_with("cargo")) return false;
            if (beyond && item.slot >= 0 && size_t(item.slot) < stats.eyes.size()) stats.eyes[item.slot] = Eye::Closed;
            return beyond;
        });
    }
    progress.previousMap = version < "FERRY9";
    if (!progress.previousMap) {
        if (!(in >> stats.defeated >> count) || count > 128) return std::nullopt;
        while (count--) {
            std::string id;
            size_t n;
            if (!(in >> std::quoted(id) >> n) || n > 512 || progress.rooms.contains(id)) return std::nullopt;
            auto& room = progress.rooms[id];
            room.actors.resize(n);
            for (auto& actor : room.actors)
                if (!ReadActor(in, actor)) return std::nullopt;
            if (!ReadVessel(in, room.ferry) || !ReadVessel(in, room.platform)) return std::nullopt;
        }
    }
    return progress;
}

bool Storage::Save(const Settings& settings) const {
    std::ostringstream out;
    out << settings.volume << ' ' << settings.scale << ' ' << settings.width << ' ' << settings.height << '\n';
    return WriteFileSafely(directory / "settings.txt", out.str());
}

Settings Storage::LoadSettings() const {
    std::ifstream in(directory / "settings.txt");
    Settings settings;
    if (!(in >> settings.volume >> settings.scale >> settings.width >> settings.height) || settings.volume < 0 ||
        settings.volume > 100 || settings.scale < 0 || settings.scale > 4 || settings.width < 0 ||
        settings.height < 0) {
        return {};
    }
    return settings;
}
