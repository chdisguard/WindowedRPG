#pragma once

#include "Display.h"
#include <utility>
#include "BackBuffer.h"

enum class Panel { Menu, Settings, ConfirmDisplay, ConfirmNew, Skills, Hud };
enum class Action { None, Continue, NewGame, Apply, Cancel, Quit, Interact, Buy };

class Interface {
public:
    Interface(HINSTANCE instance, const Display& display, SoundManager& sounds);
    ~Interface();

    void Show(Panel panel, RECT screen);
    void UpdateHud(const PlayerStats& stats, const SpriteFrame& portrait, int activeEye = -1);
    void RaiseHud();
    void AvoidPlatform(const GameWindow* platform);
    void ShowDialogue(const std::wstring& button, const std::wstring& speaker = {}, const std::wstring& line = {});
    HWND DialogueHandle() const { return dialogue; }
    void Refresh();
    Action TakeAction() { return std::exchange(action, Action::None); }
    bool TakeDisplayChange() { return std::exchange(displayChanged, false); }
    Panel Current() const { return panel; }
    HWND Handle() const { return handle; }

    std::wstring location;
    bool canContinue = false;
    Settings draft;
    int seconds = 0;
    Perk SelectedPerk() const { return Perk(selection); }

private:
    static LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM key, LPARAM data);
    void Paint(HDC target);
    void DrawMenu(HDC target) const;
    void DrawSkills(HDC target) const;
    void DrawHud(HDC target) const;
    void DrawDialogue(HDC target) const;
    void Key(int key);
    void Pointer(int x, int y, bool click);
    void Activate(int step);
    int RowCount() const;
    RECT Row(int index) const;

    BackBuffer buffer;
    const Display& display;
    SoundManager& sounds;
    HWND handle = nullptr;
    HWND dialogue = nullptr;
    std::wstring prompt, speakerName, speech;
    Panel panel = Panel::Menu;
    Action action = Action::None;
    bool displayChanged = false;
    int selection = 0;
    int width = 0;
    int height = 0;
    RECT screen{};
    int active = -1;
    bool blue = false;
    PlayerStats stats;
    const SpriteFrame* portrait = nullptr;
};
