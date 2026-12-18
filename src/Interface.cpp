#include "Interface.h"

#include <algorithm>
#include <stdexcept>
#include <windowsx.h>

Interface::Interface(HINSTANCE instance, const Display& display, SoundManager& sounds) : display(display), sounds(sounds) {
    WNDCLASSW type{};
    type.hInstance = instance;
    type.lpszClassName = L"FerryInterface";
    type.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    type.lpfnWndProc = WindowProc;
    RegisterClassW(&type);
    handle = CreateWindowExW(0, type.lpszClassName, L"Паромщик", WS_POPUP,
        0, 0, 0, 0, nullptr, nullptr, instance, this);
    if (!handle) {
        throw std::runtime_error("Cannot create interface window");
    }
    type.lpszClassName = L"FerryDialogue";
    type.hCursor = LoadCursorW(nullptr, IDC_HAND);
    RegisterClassW(&type);
    dialogue = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, type.lpszClassName, L"", WS_POPUP,
        0, 0, 0, 0, handle, nullptr, instance, this);
    if (!dialogue) throw std::runtime_error("Cannot create dialogue window");
}

Interface::~Interface() {
    DestroyWindow(handle);
}

void Interface::Show(Panel next, RECT bounds) {
    ShowDialogue({});
    screen = bounds;
    panel = next;
    selection = 0;
    if ((panel == Panel::Menu && !canContinue) || panel == Panel::ConfirmNew || panel == Panel::ConfirmDisplay) {
        selection = 1;
    }

    const bool hud = panel == Panel::Hud;
    width = panel == Panel::Settings ? 444 : 344;
    if (panel != Panel::Skills) height = Row(RowCount() - 1).bottom + 24;
    if (panel == Panel::Skills) {
        width = std::min<int>(704, bounds.right - bounds.left - 16);
        height = std::min<int>(722, bounds.bottom - bounds.top - 24);
    }
    if (hud) {
        width = 302;
        const int rows = (static_cast<int>(stats.eyes.size()) + 7) / 8;
        height = std::max(110, 86 + rows * 24) + (stats.notice ? 54 : 0);
    }
    HRGN shape = nullptr;
    if (hud) {
        shape = CreateRectRgn(0, 0, width, height);
        for (int i = 0; i < 2; ++i) {
            const int y = height + 6 + i * 44;
            HRGN cell = CreateRoundRectRgn(0, y, 92, y + 39, 15, 15);
            CombineRgn(shape, shape, cell, RGN_OR);
            DeleteObject(cell);
        }
        height += 94;
    }
    if (!SetWindowRgn(handle, shape, TRUE) && shape) DeleteObject(shape);
    const int left = bounds.left + (hud ? 18 : panel == Panel::Skills ? (bounds.right - bounds.left - width) / 2 : (bounds.right - bounds.left) / 16);
    const int top = bounds.top + (hud ? 18 : (bounds.bottom - bounds.top - height) / 2);
    SetWindowPos(handle, HWND_TOP, left, top, width, height, SWP_SHOWWINDOW | SWP_NOACTIVATE);
    if (!hud) {
        SetForegroundWindow(handle);
    }
    Refresh();
}

void Interface::UpdateHud(const PlayerStats& current, const SpriteFrame& image, int activeEye) {
    const bool pulse = activeEye >= 0 && (GetTickCount64() / 120) % 2;
    if (stats == current && portrait == &image && active == activeEye && blue == pulse) {
        return;
    }
    const bool resize = stats.notice != current.notice || stats.eyes.size() != current.eyes.size();
    active = activeEye;
    blue = pulse;
    stats = current;
    portrait = &image;
    if (panel == Panel::Skills) Refresh();
    if (panel == Panel::Hud) {
        if (resize) {
            Show(panel, screen);
        } else {
            Refresh();
        }
    }
}

void Interface::ShowDialogue(const std::wstring& button, const std::wstring& speaker, const std::wstring& line) {
    if (button == prompt && line == speech && speaker == speakerName) return;
    prompt = button;
    speakerName = speaker;
    speech = line;
    if (button.empty()) {
        ShowWindow(dialogue, SW_HIDE);
        return;
    }
    const int w = speech.empty() ? 260 : std::min<int>(760, screen.right - screen.left - 32);
    const int h = speech.empty() ? 52 : 158;
    SetWindowPos(dialogue, HWND_TOP, (screen.left + screen.right - w) / 2, screen.bottom - h - 58,
        w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(dialogue, nullptr, FALSE);
}

void Interface::AvoidPlatform(const GameWindow* platform) {
    if (panel!=Panel::Hud) return;
    const int left=screen.left+18;
    int top=screen.top+18;
    if (platform) {
        auto deck=platform->Bounds();
        // Над настилом находится кристалл. Не закрываем его даже при заходе снизу.
        if (deck.left<left+width && deck.top-33*platform->Scale()<top+height) {
            top=std::min<int>(deck.bottom+12,screen.bottom-height);
            if(top<deck.bottom) {
                SetWindowPos(handle,nullptr,screen.right-width-18,screen.top+18,0,0,
                    SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);
                return;
            }
        }
    }
    RECT old{};
    GetWindowRect(handle,&old);
    if(old.left!=left || old.top!=top)
        SetWindowPos(handle,nullptr,left,top,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);
}

void Interface::RaiseHud() {
    // Держим портрет над игровыми окнами, пока у игры есть фокус.
    SetWindowPos(handle, HWND_TOP, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE);
}

void Interface::Refresh() {
    InvalidateRect(handle, nullptr, FALSE);
}

int Interface::RowCount() const {
    if (panel == Panel::Skills) return PerkCount;
    if (panel == Panel::Menu) return 4;
    if (panel == Panel::Settings) return 4;
    return 2;
}

RECT Interface::Row(int index) const {
    if (panel == Panel::Skills) {
        const auto& node = Tree[index];
        const int pitch = (height - 150) / 10;
        const int center = width / 2 + node.side * (width / 4 - 10);
        const int half = width / 4 - 24;
        const int top = 62 + pitch * node.row;
        return {center - half, top, center + half, top + pitch - 12};
    }
    // Одинаковая геометрия для отрисовки кнопок и проверки кликов.
    const int top = (panel == Panel::Settings ? 76 : 124) + index * 64;
    return {24, top, width - 24, top + 52};
}

void Interface::Activate(int step) {
    if (panel == Panel::Skills) {
        action = Action::Buy;
        return;
    }
    if (panel == Panel::Menu) {
        switch (selection) {
        case 0:
            if (!canContinue) return;
            action = Action::Continue;
            break;
        case 1:
            if (canContinue) Show(Panel::ConfirmNew, screen);
            else action = Action::NewGame;
            break;
        case 2: Show(Panel::Settings, screen); break;
        case 3: action = Action::Quit; break;
        }
    } else if (panel == Panel::Settings) {
        switch (selection) {
        case 0: draft.volume = std::clamp(draft.volume + step * 5, 0, 100); break;
        case 1: display.Cycle(draft, step); break;
        case 2: action = Action::Apply; break;
        case 3: action = Action::Cancel; break;
        }
    } else if (selection == 1) {
        action = Action::Cancel;
    } else {
        action = panel == Panel::ConfirmNew ? Action::NewGame : Action::Apply;
    }
    sounds.SetMasterVolume(draft.volume);
    sounds.PlayEvent(Sound::Click);
    Refresh();
}

void Interface::Key(int key) {
    if (panel == Panel::Skills && (key == VK_LEFT || key == VK_RIGHT || key == VK_UP || key == VK_DOWN)) {
        const auto& here = Tree[selection];
        const int row = here.row + (key == VK_UP ? -1 : key == VK_DOWN ? 1 : 0);
        const int side = key == VK_LEFT ? -1 : key == VK_RIGHT ? 1 : here.side;
        for (int i = 0; i < PerkCount; ++i) {
            if (Tree[i].row == row && (!Tree[i].side || Tree[i].side == (side ? side : -1))) selection = i;
        }
        Refresh();
    } else if (key == VK_ESCAPE || (panel == Panel::Skills && key == VK_TAB)) {
        if (panel != Panel::Menu) action = Action::Cancel;
        else if (canContinue) action = Action::Continue;
    } else if (key == VK_UP || key == VK_DOWN) {
        const int count = RowCount();
        const int step = key == VK_UP ? -1 : 1;
        do {
            selection = (selection + step + count) % count;
        } while (panel == Panel::Menu && selection == 0 && !canContinue);
        Refresh();
    } else if (key == VK_RETURN || key == VK_SPACE) {
        Activate(1);
    } else if (panel == Panel::Settings && selection < 2 && (key == VK_LEFT || key == VK_RIGHT)) {
        Activate(key == VK_LEFT ? -1 : 1);
    }
}

void Interface::Pointer(int x, int y, bool click) {
    for (int i = 0; i < RowCount(); ++i) {
        const RECT row = Row(i);
        if (!PtInRect(&row, {x, y}) || (panel == Panel::Menu && i == 0 && !canContinue)) {
            continue;
        }
        if (selection != i) {
            selection = i;
            Refresh();
        }
        if (click) {
            Activate(x < row.right - 102 ? -1 : 1);
        }
        return;
    }
}

LRESULT CALLBACK Interface::WindowProc(HWND hwnd, UINT message, WPARAM key, LPARAM data) {
    if (message == WM_NCCREATE) {
        auto* create = reinterpret_cast<CREATESTRUCTW*>(data);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
    }
    auto* ui = reinterpret_cast<Interface*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!ui) return DefWindowProcW(hwnd, message, key, data);
    if (hwnd == ui->dialogue) {
        if (message == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
        if (message == WM_LBUTTONUP) ui->action = Action::Interact;
        if (message == WM_PAINT) {
            PAINTSTRUCT paint{};
            HDC dc = BeginPaint(hwnd, &paint);
            ui->DrawDialogue(dc);
            EndPaint(hwnd, &paint);
            return 0;
        }
        if (message == WM_CLOSE || message == WM_ERASEBKGND) return 1;
        return DefWindowProcW(hwnd, message, key, data);
    }
    switch (message) {
    case WM_DISPLAYCHANGE:
        ui->displayChanged = true;
        return 0;
    case WM_ERASEBKGND: return 1;
    case WM_CLOSE: PostQuitMessage(0); return 0;
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        HDC dc = BeginPaint(hwnd, &paint);
        ui->Paint(dc);
        EndPaint(hwnd, &paint);
        return 0;
    }
    case WM_NCHITTEST:
        return ui->panel == Panel::Hud ? HTTRANSPARENT : HTCLIENT;
    case WM_MOUSEMOVE:
    case WM_LBUTTONUP:
        if (ui->panel != Panel::Hud) {
            ui->Pointer(GET_X_LPARAM(data), GET_Y_LPARAM(data), message == WM_LBUTTONUP);
        }
        return 0;
    case WM_KEYDOWN:
        if (ui->panel != Panel::Hud && (!(data & (1L << 30)) || key == VK_LEFT || key == VK_RIGHT)) {
            ui->Key(static_cast<int>(key));
        }
        return 0;
    }
    return DefWindowProcW(hwnd, message, key, data);
}
