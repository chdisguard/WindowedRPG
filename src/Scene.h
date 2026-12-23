#pragma once

#include "Progress.h"

enum class Anchor { Start, Center, End };

struct TileObject {
    int x;
    int y;
    std::wstring sprite;
    Hitbox hitbox = BoxBase;
    bool autoFly = false;
    std::string powerId;
    float damageFactor = 0.15f;
    int spriteSize = TileSize;
};

struct SceneWindow {
    Floor floor;
    Anchor horizontal = Anchor::Center;
    Anchor vertical = Anchor::Center;
    int offsetX = 0;
    int offsetY = 0;
    bool movable = false;
    std::vector<TileObject> objects;
};

struct Dialogue {
    std::wstring action, speaker;
    std::vector<std::wstring> lines;
};

struct SceneCharacter {
    size_t window;
    Position position;
    CharacterProfile profile;
    Dialogue dialogue;
    bool afterCaptain = false;
};

struct SceneLayout {
    int scale;
    std::vector<RECT> windows;
};

class Scene {
public:
    std::string name;
    std::vector<SceneWindow> windows;
    size_t playerWindow = 0;
    Position playerStart{24, 24};
    std::vector<SceneCharacter> npcs;
    Dialogue dock;
    std::array<std::string, 4> exits;
    std::vector<Landmark> marks;
    std::optional<Floor> sealedFloor;
    int radiusX = 0, radiusY = 0, zoom = 1;
    bool flightOnly = false;
    SceneLayout Arrange(RECT screen, int maxScale = DefaultPixelScale) const;
};

class SceneMap {
public:
    SceneMap(HINSTANCE instance, CharacterProfile playerProfile = {L"Sprites/Student"});

    void Add(Scene scene);
    void BuildAtlas();
    void DeveloperMenu();
    bool testing = false;
    Dialogue Journal() const;
    const Dialogue* Interact();
    void SetFlight(bool pressed, Position velocity, float dt);
    void Start(const std::string& name);
    bool Switch(ScreenExit exit);
    void RefreshMonitor(int scale = 0);

    RECT Screen() const { return screen; }

    HMONITOR Monitor() const { return monitor; }

    void ShowIslands(bool visible);
    bool CanRestore(const Progress& progress) const;
    void Restore(const Progress& progress);
    Progress Snapshot() const;

    // Эти данные живут дольше персонажа, который пересоздаётся при смене сцены.
    PlayerStats stats;
    bool Update(Position velocity, float dt);
    const Dialogue* Nearby() const;

    World& GetWorld() { return world; }

    Character& Player() { return *player; }

    const std::vector<Character*>& NPCs() const { return npcs; }

    const std::string& Current() const { return current->name; }

private:
    bool Travel(ScreenExit exit, bool aboard, bool stone = true);
    void CheckQuest();
    unsigned CargoHere() const;
    void Adapt(Progress& save) const;
    const Dialogue* QuestTalk(bool activate) const;
    mutable Dialogue prompt;
    FloatingWindow air;
    Position airborne{};
    bool inAir = false;
    bool atlas = false;
    std::unordered_map<std::string, RoomState> rooms;
    void RememberRoom();
    void TransferItems(const std::string& destination, const ActorState& spawn);
    void ContinueFlight(ScreenExit exit);
    std::optional<ActorState> PlatformEntry(const Scene& next, SceneLayout& layout, ScreenExit exit) const;
    bool CanAscend() const;
    void BeginFlight();
    bool LandHero();
    void EndFlight(bool landed);
    void UpdateFall(float dt);
    void DrawLightning(POINT eyes);
    void UpdateEnemies(float dt);
    void UpdateRave(float dt);
    double raveTime = 0;
    bool raveAudio = false;
    void UpdateSky(float dt);
    void UpdateGates(float dt);
    float flightTime = 0;
    Sprite ascent;
    FloatingWindow lightning, gateView;
    float gateTime[2]{};
    float nextBolt = 0;
    float fallTime = 0;
    std::optional<Progress> returnPoint;
    float protection = 0;
    void Pursue(Character& enemy, const CharacterProfile& profile, float dt);
    RECT MonitorBounds();
    std::optional<ActorState> Entry(const Scene& scene, const SceneLayout& layout, ScreenExit exit) const;
    void Open(const Scene& scene, const SceneLayout& layout, ActorState hero,
              const std::vector<ActorState>& savedNPCs = {});

    std::unordered_map<std::string, TileObject> powers;
    std::vector<ItemState> items;
    std::unordered_map<std::string, std::vector<int>> npcHealth;
    std::vector<int> CurrentHealth() const;
    float respawnTime = 0;
    float patrolTime = 0;
    HINSTANCE instance;
    CharacterProfile playerProfile;
    HMONITOR monitor;
    RECT screen{};
    int maxScale = DefaultPixelScale;
    std::unordered_map<std::string, Scene> scenes;
    World world;
    const Scene* current = nullptr;
    std::vector<GameWindow*> activeWindows;
    Character* player = nullptr;
    std::vector<Character*> npcs;
};

void CreateScenes(SceneMap& map);
