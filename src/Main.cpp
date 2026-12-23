#include "Scene.h"
#include "Interface.h"

#include <algorithm>
#include <cstdlib>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <stdexcept>

namespace {
    bool KeyDown(int key) {
        return (GetAsyncKeyState(key) & 0x8000) != 0;
    }

    Position PlayerVelocity() {
        const float x = static_cast<float>(KeyDown('D') || KeyDown(VK_RIGHT)) -
            static_cast<float>(KeyDown('A') || KeyDown(VK_LEFT));
        const float y = static_cast<float>(KeyDown('S') || KeyDown(VK_DOWN)) -
            static_cast<float>(KeyDown('W') || KeyDown(VK_UP));
        const float length = std::hypot(x, y);
        // Нормализуем направление, чтобы по диагонали игрок не бегал быстрее.
        if (length > 0) {
            return {x * 100.0f / length, y * 100.0f / length};
        }
        return {0, 0};
    }

    using Clock = std::chrono::steady_clock;

    std::filesystem::path SaveDirectory() {
        wchar_t* path = nullptr;
        size_t length = 0;
        _wdupenv_s(&path, &length, L"LOCALAPPDATA");
        if (!path) {
            throw std::runtime_error("LOCALAPPDATA is unavailable");
        }
        std::filesystem::path directory(path);
        std::free(path);
        return directory / "WindowedRPG";
    }

    class Game {
    public:
        explicit Game(HINSTANCE instance) : map(instance), display(map.Monitor()), ui(instance, display, map.GetWorld().sounds) {
            CreateScenes(map);
            map.BuildAtlas();
            saved = storage.LoadGame();
            if (saved && !map.CanRestore(*saved)) {
                saved.reset();
            }
            settings = storage.LoadSettings();
            settings.scale = 0;
            map.GetWorld().sounds.Initialize(settings.volume);
            if (!display.Apply(settings)) {
                settings.width = settings.height = 0;
            }
            map.RefreshMonitor(settings.scale);
            ShowMenu();
        }

        int Run() {
            constexpr float step = 1.0f / 60;
            float elapsed = 0;
            auto last = Clock::now();
            while (!quit) {
                ProcessMessages();
                // Windows сообщает о смене разрешения, поэтому опрашивать монитор каждый кадр не нужно.
                if (ui.TakeDisplayChange()) {
                    RefreshScreen(ui.Current() == Panel::ConfirmDisplay ? ui.draft.scale : settings.scale);
                }
                if (quit) break;
                const auto now = Clock::now();
                const bool running = ui.Current() == Panel::Hud && SyncWindows();
                map.GetWorld().sounds.PauseRave(!running || conversation);
                if (running) {
                    elapsed += std::min(std::chrono::duration<float>(now - last).count(), 0.1f);
                    if (elapsed >= step) {
                        while (elapsed >= step) {
                            Tick(step, now);
                            elapsed -= step;
                        }
                        DrawGame();
                    }
                } else {
                    elapsed = 0;
                    UpdateMenu();
                }
                last = now;
                // В меню симуляция стоит. Новое сообщение сразу разбудит поток.
                MsgWaitForMultipleObjects(0, nullptr, FALSE, ui.Current() == Panel::Hud ? 1 : 50, QS_ALLINPUT);
            }
            if (playing && (ui.Current() == Panel::Hud || saveFailed)) SaveGame();
            return 0;
        }

    private:
        SceneMap map;
        Display display;
        Interface ui;
        Storage storage{SaveDirectory()};
        Settings settings;
        std::optional<Progress> saved;
        Clock::time_point deadline;
        Clock::time_point nextSave;
        HWND lastFocus = nullptr;
        const Dialogue* conversation = nullptr;
        size_t line = 0;
        bool playing = false;
        bool quit = false;
        bool saveFailed = false;

        void SaveGame() {
            nextSave = Clock::now() + std::chrono::seconds(10);
            if (map.testing) return;
            const bool success = storage.Save(map.Snapshot());
            if (!success && !saveFailed) {
                MessageBoxW(ui.Handle(), L"Не удалось записать прогресс на диск.", L"Паромщик", MB_ICONERROR);
            }
            saveFailed = !success;
        }

        void ShowMenu() {
            ui.canContinue = playing || saved.has_value();
            map.GetWorld().sounds.SetMasterVolume(settings.volume);
            ui.draft = settings;
            ui.Show(Panel::Menu, map.Screen());
        }

        bool SyncWindows() {
            auto& world = map.GetWorld();
            HWND focus = GetForegroundWindow();
            const bool minimized = world.Minimized() || IsIconic(ui.Handle());
            if (focus == ui.Handle() && !IsIconic(focus)) {
                const HWND island = map.Player().object.window->Handle();
                if (IsIconic(island)) ShowWindow(island, SW_SHOWNOACTIVATE);
                SetForegroundWindow(island);
                focus = GetForegroundWindow();
            }
            if (world.HasFocus() && !IsIconic(focus) && (focus != lastFocus || minimized)) {
                world.RaiseIslands(focus);
                if (IsIconic(ui.Handle())) ShowWindow(ui.Handle(), SW_SHOWNOACTIVATE);
                world.RaiseFloatingWindows();
                ui.RaiseHud();
            }
            lastFocus = focus;
            // У свёрнутых окон Windows подменяет координаты. Не используем их в физике.
            if (minimized && (world.Minimized() || IsIconic(ui.Handle()))) {
                world.StopDrag();
                return false;
            }
            return true;
        }

        Dialogue journal;

        void Interact() {
            if (conversation) {
                if (++line >= conversation->lines.size()) conversation = nullptr;
            } else {
                conversation = map.Interact();
                if (!conversation) return;
                map.GetWorld().StopDrag();
                line = 0;
            }
            map.GetWorld().sounds.PlayEvent(Sound::Click);
            DrawGame();
        }

        void DrawGame() {
            const auto& front = *map.Player().idle[static_cast<size_t>(Facing::South)];
            const auto& id = map.Current();
            const auto label = id.size()<=3 ? std::wstring(id.begin(),id.end()) + (map.testing ? L" DEV" : L"  J") : L"";
            if (ui.location!=label) {
                ui.location = label;
                ui.Refresh();
            }
            ui.UpdateHud(map.stats, front.front(), map.GetWorld().ActiveEye());
            ui.AvoidPlatform(map.GetWorld().Ferry(true));
            map.GetWorld().Redraw();
            if (conversation) {
                ui.ShowDialogue(line + 1 == conversation->lines.size() ? L"Закрыть" : L"Далее",
                    conversation->speaker, conversation->lines[line]);
            } else {
                const auto* nearby = map.GetWorld().ActiveEye() < 0 ? map.Nearby() : nullptr;
                ui.ShowDialogue(nearby ? nearby->action : L"");
            }
        }

        void Begin(bool newGame) {
            const bool starting = newGame || !playing;
            if (newGame) {
                map.testing = false;
                map.Start("A1");
            } else if (!playing) {
                if (!saved) return;
                map.Restore(*saved);
            }
            playing = true;
            saved.reset();
            map.ShowIslands(true);
            SetForegroundWindow(map.Player().object.window->Handle());
            ui.Show(Panel::Hud, map.Screen());
            DrawGame();
            if (starting) SaveGame();
        }

        void ProcessMessages() {
            MSG message{};
            while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
                if (message.message == WM_QUIT) {
                    quit = true;
                    return;
                }
                if (ui.Current()==Panel::Hud && message.message==WM_KEYDOWN && message.wParam=='J' &&
                    !(message.lParam & (1L<<30)) && map.Current().size()<=3) {
                    if (conversation==&journal) conversation=nullptr;
                    else if (!conversation) {
                        journal = map.Journal();
                        line = 0;
                        conversation = &journal;
                        map.GetWorld().StopDrag();
                    }
                    DrawGame();
                    continue;
                }
                if (ui.Current()==Panel::Hud && message.message==WM_KEYDOWN && message.wParam==VK_F2) {
                    if (!(message.lParam & (1L<<30))) {
                        conversation = nullptr;
                        map.GetWorld().sounds.PauseRave(true);
                        map.DeveloperMenu();
                        DrawGame();
                    }
                    continue;
                }
                if (ui.Current() == Panel::Hud && !conversation && message.message == WM_KEYDOWN &&
                    message.wParam == VK_TAB && !(message.lParam & (1L << 30))) {
                    map.stats.notice = false;
                    map.ShowIslands(false);
                    ui.UpdateHud(map.stats, map.Player().idle[1]->front());
                    ui.Show(Panel::Skills, map.Screen());
                    SaveGame();
                    continue;
                }
                if (ui.Current() == Panel::Hud && message.message == WM_KEYDOWN &&
                    (message.wParam == 'E' || (conversation && message.wParam == VK_RETURN))) {
                    if (!(message.lParam & (1L << 30))) Interact();
                    continue;
                }
                if (message.message == WM_KEYDOWN && message.wParam == VK_ESCAPE &&
                    ui.Current() == Panel::Hud && !(message.lParam & (1L << 30))) {
                    if (conversation) {
                        conversation = nullptr;
                        DrawGame();
                        continue;
                    }
                    SaveGame();
                    map.ShowIslands(false);
                    ShowMenu();
                    continue;
                }
                if (ui.Current() == Panel::Hud && !conversation && message.hwnd != ui.DialogueHandle() &&
                    map.GetWorld().Mouse(message, map.stats.eyes)) continue;
                TranslateMessage(&message);
                DispatchMessageW(&message);
                Handle(ui.TakeAction());
                if (quit) return;
            }
        }

        void Tick(float step, Clock::time_point now) {
            if (conversation) return;
            auto& world = map.GetWorld();
            const auto velocity = world.HasFocus() ? PlayerVelocity() : Position{};
            const bool switched = map.Update(velocity, step);
            if (switched || now >= nextSave) SaveGame();
        }

        void RefreshScreen(int scale) {
            const auto before = map.Screen();
            map.RefreshMonitor(scale);
            const auto after = map.Screen();
            if (!EqualRect(&before, &after)) {
                ui.Show(ui.Current(), after);
            }
        }

        void Cancel() {
            if (ui.Current() == Panel::ConfirmDisplay) {
                display.Apply(settings);
                RefreshScreen(settings.scale);
            }
            ShowMenu();
        }

        void UpdateMenu() {
            const bool preview = ui.Current() == Panel::ConfirmDisplay;
            if (preview) {
                const auto remaining = std::chrono::ceil<std::chrono::seconds>(deadline - Clock::now()).count();
                if (remaining <= 0) {
                    Cancel();
                } else if (ui.seconds != remaining) {
                    ui.seconds = static_cast<int>(remaining);
                    ui.Refresh();
                }
            }
        }

        void ApplySettings() {
            const bool resolutionChanged = settings.width != ui.draft.width || settings.height != ui.draft.height;
            if (resolutionChanged && ui.Current() == Panel::Settings) {
                if (!display.Apply(ui.draft)) {
                    MessageBoxW(ui.Handle(), L"Монитор не принял этот режим.", L"Паромщик", MB_ICONWARNING);
                    return;
                }
                // Пока игрок не подтвердил режим, храним предыдущие настройки для отката.
                deadline = Clock::now() + std::chrono::seconds(15);
                ui.seconds = 15;
                map.RefreshMonitor(ui.draft.scale);
                ui.Show(Panel::ConfirmDisplay, map.Screen());
                return;
            }
            settings = ui.draft;
            map.RefreshMonitor(settings.scale);
            if (!storage.Save(settings)) {
                MessageBoxW(ui.Handle(), L"Настройки применены только до выхода из игры.", L"Паромщик", MB_ICONWARNING);
            }
            ShowMenu();
        }

        void Handle(Action action) {
            switch (action) {
            case Action::Interact: if (ui.Current() == Panel::Hud) Interact(); break;
            case Action::Continue: Begin(false); break;
            case Action::NewGame: Begin(true); break;
            case Action::Apply: ApplySettings(); break;
            case Action::Buy:
                if (ui.Current() == Panel::Skills && map.stats.Buy(ui.SelectedPerk())) {
                    map.GetWorld().sounds.PlayEvent(Sound::Click);
                    ui.UpdateHud(map.stats, map.Player().idle[1]->front());
                    SaveGame();
                }
                break;
            case Action::Cancel:
                if (ui.Current() == Panel::Skills) Begin(false);
                else Cancel();
                break;
            case Action::Quit: quit = true; break;
            case Action::None: break;
            }
        }
    };
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    // Координаты монитора и окон должны быть физическими пикселями даже при разном DPI.
    if (!SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)) {
        SetProcessDPIAware();
    }

    // Пути к спрайтам считаются от папки exe, независимо от того, откуда его запустили.
    wchar_t executable[MAX_PATH]{};
    GetModuleFileNameW(nullptr, executable, MAX_PATH);

    Gdiplus::GdiplusStartupInput input;
    ULONG_PTR token = 0;
    if (Gdiplus::GdiplusStartup(&token, &input, nullptr) != Gdiplus::Ok) {
        MessageBoxW(nullptr, L"GDI+ initialization failed", L"Windowed RPG", MB_ICONERROR);
        return 1;
    }

    int result = 1;
    try {
        std::filesystem::current_path(std::filesystem::path(executable).parent_path());
        result = Game(instance).Run();
    } catch (const std::exception& error) {
        MessageBoxA(nullptr, error.what(), "Windowed RPG", MB_ICONERROR);
    }
    // Мир и его спрайты уже уничтожены, теперь можно выключить GDI+.
    Gdiplus::GdiplusShutdown(token);
    return result;
}
