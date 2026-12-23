#pragma once

#include "GameWindow.h"
#include "Sprite.h"
#include "SoundManager.h"

#include <array>
#include <deque>
#include <optional>

struct Position {
    float x;
    float y;
};

struct Vessel {
    struct Object* crystal = nullptr;
    Position remainder{};
    POINT berth{}, deckOrigin{};

    bool AtBerth() const { return berth.x == deckOrigin.x && berth.y == deckOrigin.y; }
};

struct FerryState {
    Position fraction{};
    int slot = -1;
};

enum class Edge { Left, Right, Top, Bottom };

struct Connection {
    GameWindow* from;
    GameWindow* to;
    Edge edge;
    int boundary;
    // Участок общей границы в исходных пикселях относительно окна from.
    int start;
    int end;
};

struct ScreenExit {
    Edge edge;
    float along; // Положение вдоль края экрана от 0 до 1.
};

// Смещение задаёт центр хитбокса относительно центра предмета или опоры под ногами.
struct Hitbox {
    float width;
    float height;
    float offsetX = 0;
    float offsetY = 0;
};

inline constexpr Hitbox BoxBase{14, 7, 0, 5.5f};

enum class Eye { Missing, Closed, Open };
enum class Motion { Patrol, Held, Inventory, Falling, Outside };

struct Character;
struct PlayerStats;

struct ItemState {
    std::string id, scene;
    size_t window = 0;
    Position position{};
    int slot = -1;
    bool inventory = false;
};

struct Flight {
    std::vector<const Character*> contacts;
    Motion motion = Motion::Patrol;
    Position velocity{}, desired{};
    float lift = 0;
    float phase = 0;
    int slot = -1;
    FloatingWindow view;
    float speed = 64;
    float time = 0;
};

struct Object {
    GameWindow* window;
    Position position;
    Sprite sprite;
    int spriteSize = 48;
    Hitbox hitbox = BoxBase;
    std::unique_ptr<Flight> flight;
    std::string powerId;
    float damageFactor = 0.15f;
    Character* captive = nullptr;
};

enum class Facing { North, South, West, East };

// Минимальная опора на полу в игровых пикселях. На углу действуют оба отступа.
struct Footprint {
    float left = 4;
    float right = 4;
    float top = 4;
};

struct CharacterProfile {
    std::wstring folder;
    int size = 48;     // Высота и ширина спрайта в игровых пикселях.
    int pivotX = 0;    // Насколько правее центра спрайта расположена опора.
    int clearance = 0; // Дополнительный просвет между опорой и нижним пикселем тела.
    Footprint support;
    Hitbox hitbox{10, 5, 0, -3};
    int maxHealth = 100;
    bool aerial = false, boss = false, giantSlime = false;
    bool crab = false;
    int reward = 12, attack = 6;
    float speed = 34, reach = 20, recovery = 1.4f;
    bool enemy = false, smallEnemy = false, NotStaggerable = false;
};

struct Health {
    int health = 100;
    int maxHealth = 100;
    bool operator==(const Health&) const = default;
};

struct Character {
    // У героя здоровье живёт в статистике между сценами, у NPC — в самом персонаже.
    explicit Character(int maximum = 100, Health* persistent = nullptr)
        : localHealth{maximum, maximum}, hp(persistent ? *persistent : localHealth) {}

    Character(const Character&) = delete;
    Character& operator=(const Character&) = delete;
    Health localHealth;
    Health& hp;

    bool Alive() const { return hp.health > 0; }

    bool TakeDamage(int amount);
    PlayerStats* stats = nullptr;
    bool enemy = false, NotStaggerable = false, held = false;
    bool aerial = false, boss = false, giantSlime = false;
    bool alerted = false, dancing = false;
    const SpriteClip* dance = nullptr;
    mutable FloatingWindow sky;
    int reward = 12;
    float stun = 0, cooldown = 0, windup = 0;
    Position knockback{};

    bool Visible() const { return !held && (Alive() || object.sprite.FlashTime() > 0.82f); }

    Object object;
    // Позиция персонажа задаёт опору под ногами. У предметов по-прежнему используется центр.
    Footprint support;
    float footOffset = 0;
    int pivotX = 0;
    Gdiplus::Rect SpriteRect(const GameWindow& view) const;
    std::array<const SpriteClip*, 4> idle;
    std::array<const SpriteClip*, 4> walk;
    Facing facing = Facing::South;
};

struct Barrier {
    Position start, end;
    unsigned bit = 0; // Ноль означает неподвижную стену.
};

struct Landmark {
    Position at;
    char kind;
    unsigned bit;
};

class World {
    friend class SceneMap;

public:
    bool archipelago = false;
    bool ferryLocked = false;
    bool ascending = false;
    unsigned openLocks = 0;
    std::vector<Barrier> barriers;
    void BuildBarriers();
    bool CrossesBarrier(const GameWindow& window,Position from,Position to) const;
    void ReleasePower();
    void FreeDancers();
    void Storm(Position center, float time, float dt);

    RECT Screen() const { return screen; }

    std::vector<Landmark> marks;
    void DrawMarks(Gdiplus::Graphics& graphics, const GameWindow& window) const;
    World();
    PlayerStats* stats = nullptr;
    void ReleaseCaptives(std::vector<Eye>& eyes) const;
    SoundManager sounds;
    GameWindow& AddWindow(HINSTANCE instance, Floor floor, int scale, bool movable, int x, int y);
    Object& PlaceObject(GameWindow& window, int tileX, int tileY, const std::wstring& spritePath,
                        Hitbox hitbox = BoxBase, bool autoFly = false);
    Character& AddCharacter(GameWindow& window, Position position, const CharacterProfile& profile,
                            Health* persistent = nullptr);

    void Snap(GameWindow& moving);
    void Disconnect(GameWindow& moving);
    void RefreshConnections();
    std::optional<ScreenExit> Move(Character& character, Position velocity, float dt);
    void Clear();

    void SetScreen(RECT bounds) { screen = bounds; }

    void Update(float dt);
    void Draw(GameWindow& window, HDC target) const;
    void Redraw() const;
    void RaiseFloatingWindows() const;
    bool Minimized() const;
    void RaiseIslands(HWND active) const;
    bool HasFocus() const;
    std::optional<FerryState> FerryPosition(bool stone = false) const;
    void RestoreVessels(const std::optional<FerryState>& ferry, const std::optional<FerryState>& platform,
                        bool relayout = false);

    GameWindow* Ferry(bool stone = false) const {
        auto* crystal = vessels[stone].crystal;
        return crystal ? crystal->window : nullptr;
    }

    std::optional<ScreenExit> crossing;
    void UpdatePower(Character& player, std::vector<Eye>& eyes, float dt);
    bool Mouse(const MSG& message, std::vector<Eye>& eyes);
    void StopDrag();
    int ActiveEye() const;
    void CaptureItems(std::vector<ItemState>& items, const std::string& scene) const;
    void RestoreItem(const ItemState& state, const std::wstring& spritePath, Hitbox hitbox, float damageFactor);

private:
    std::vector<const GameWindow*> ConnectedWindows(const GameWindow& window) const;
    float LimitByCollisions(const Object& mover, float distance, bool horizontal) const;
    bool CanPlace(const GameWindow& moving, const RECT& candidate) const;
    void KeepSupported(Character& character) const;
    bool CanStand(const GameWindow& window, Position position, Footprint support) const;
    std::optional<ScreenExit> MoveAlongAxis(Character& character, float distance, bool horizontal);

    Object* Pick(POINT point);
    void CreateFerry(GameWindow& deck);
    void ConnectFerry(GameWindow& deck, GameWindow& island);
    void Sail(Vessel& vessel, Position delta);
    Vessel vessels[2];

    Vessel* VesselOf(const Object* item) {
        for (auto& v : vessels)
            if (v.crystal == item) return &v;
        return nullptr;
    }

    void Land(Object& object);
    void CheckImpacts(Object& item, Position start);
    void DrawPower() const;
    void LimitGateMotion(Object& item, Position start) const;
    Object* hovered = nullptr;
    Object* dragged = nullptr;
    Object* lastClick = nullptr;
    POINT clickPoint{};
    DWORD clickTime = 0;
    Position grab{};
    float hoverPhase = 0;

    SpriteLibrary sprites;
    FloorSprites floorSprites;
    std::vector<std::unique_ptr<GameWindow>> windows;
    mutable FloatingWindow hoverView;
    std::vector<Connection> connections;
    std::deque<Object> objects;
    std::vector<std::unique_ptr<Character>> characters;
    RECT screen{};
};
