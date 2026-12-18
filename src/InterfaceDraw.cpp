#include "Interface.h"
#include <bit>

#include <algorithm>
#include <string_view>

namespace {
    constexpr COLORREF white = RGB(248, 248, 248);
    constexpr COLORREF black = RGB(0, 0, 0);
    constexpr COLORREF muted = RGB(114, 114, 114);

    void Fill(HDC dc, RECT rect, COLORREF color) {
        SetDCBrushColor(dc, color);
        FillRect(dc, &rect, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    }

    void Frame(HDC dc, RECT rect, COLORREF color, int thickness = 2) {
        Fill(dc, rect, color);
        InflateRect(&rect, -thickness, -thickness);
        Fill(dc, rect, black);
    }

    void Text(HDC dc, RECT rect, const std::wstring& label, int size, COLORREF color, UINT align = DT_CENTER) {
        HFONT font = CreateFontW(-size, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, L"Segoe UI");
        auto previous = SelectObject(dc, font);
        SetTextColor(dc, color);
        SetBkMode(dc, TRANSPARENT);
        DrawTextW(dc, label.c_str(), -1, &rect, align | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(dc, previous);
        DeleteObject(font);
    }

    // Маленькие значки рисуем целыми пикселями, как спрайты в игре.
    void Icon(HDC dc, int x, int y, int scale, COLORREF color, std::initializer_list<std::string_view> rows) {
        for (auto row : rows) {
            int left = x;
            for (char pixel : row) {
                if (pixel == '#') Fill(dc, {left, y, left + scale, y + scale}, color);
                left += scale;
            }
            y += scale;
        }
    }

    void Ferry(HDC dc) {
        Icon(dc, 112, 22, 4, white, {
            "               #              ",
            "               #####          ",
            "               ###            ",
            "               #              ",
            "          ##########          ",
            "           #  #  ##           ",
            "           #  #  ##           ",
            "       ################       ",
            "       #   #   #   #  #       ",
            "   ########################   ",
            "    #                    #    ",
            "     ####################     "
        });
        for (int i = 0; i < 9; ++i) {
            Icon(dc, 64 + i * 24, 76, 2, white, {"   ####     "," ##    ##   ","#        ###"});
        }
        Icon(dc, 238, 24, 3, white, {"  #### "," ####  ","####   ","####   ","#####  "," ######","  #### "});
        for (POINT point : {POINT{78, 42}, POINT{109, 24}, POINT{263, 57}}) {
            Icon(dc, point.x, point.y, 2, white, {" # ","###"," # "});
        }
        Fill(dc, {128, 94, 216, 96}, white);
        Fill(dc, {150, 101, 194, 103}, white);
    }

    void EyeIcon(HDC dc, int x, int y, Eye state, COLORREF pupil) {
        if (state == Eye::Open) {
            Icon(dc, x, y, 2, white, {"   ####   "," ##    ## ","#   ##   #","#   ##   #"," ##    ## ","   ####   "});
            Fill(dc, {x + 8, y + 4, x + 12, y + 8}, pupil);
        } else if (state == Eye::Closed) {
            Icon(dc, x, y, 2, white, {"          ","#        #"," ##    ## ","   ####   ","  # ## #  "," #      # "});
        }
    }
}

void Interface::DrawMenu(HDC dc) const {
    const wchar_t* mainLabels[] = {L"Продолжить", L"Новая игра", L"Настройки", L"Выход"};
    const wchar_t* settingsLabels[] = {L"Громкость", L"Разрешение", L"Применить", L"Назад"};
    const wchar_t* confirmation[] = {L"Подтвердить", L"Отмена"};
    const wchar_t* const* labels = mainLabels;
    if (panel == Panel::Menu) {
        Ferry(dc);
    } else if (panel == Panel::Settings) {
        labels = settingsLabels;
        Text(dc, {0, 10, width, 66}, L"Настройки", 26, white);
    } else {
        labels = confirmation;
        const bool mode = panel == Panel::ConfirmDisplay;
        Text(dc, {0, 16, width, 62}, mode ? L"Оставить разрешение?" : L"Начать заново?", 23, white);
        const auto note = mode ? L"Возврат через " + std::to_wstring(seconds) + L" с" : L"Текущий прогресс будет заменён";
        Text(dc, {0, 60, width, 99}, note, 17, white);
    }

    for (int i = 0; i < RowCount(); ++i) {
        RECT row = Row(i);
        const bool selected = i == selection;
        const bool disabled = panel == Panel::Menu && i == 0 && !canContinue;
        const auto ink = disabled ? muted : selected ? black : white;
        if (selected) Fill(dc, row, white);
        else Frame(dc, row, ink);
        if (panel == Panel::Settings && i < 2) {
            const std::wstring values[] = {std::to_wstring(draft.volume) + L"%", display.Label(draft)};
            row.left += 16;
            Text(dc, row, labels[i], 20, ink, DT_LEFT);
            const int center = row.right - 102;
            Text(dc, {center - 74, row.top, center + 74, row.bottom}, values[i], 19, ink);
            Icon(dc, center - 88, row.top + 19, 3, ink, {"  #"," # ","#  "," # ","  #"});
            Icon(dc, center + 79, row.top + 19, 3, ink, {"#  "," # ","  #"," # ","#  "});
        } else {
            Text(dc, row, labels[i], 22, ink);
            if (selected) {
                Icon(dc, row.left + 18, row.top + 19, 3, ink, {"#  ","## ","###","## ","#  "});
            }
        }
    }
}

void Interface::DrawDialogue(HDC dc) const {
    RECT bounds{};
    GetClientRect(dialogue, &bounds);
    Frame(dc, bounds, white, 3);
    const int w = bounds.right;
    if (!speech.empty()) {
        Text(dc, {24, 12, w - 24, 40}, speakerName, 19, white, DT_LEFT);
        HFONT font = CreateFontW(-22, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
            0, 0, ANTIALIASED_QUALITY, 0, L"Segoe UI");
        auto old = SelectObject(dc, font);
        RECT area{24, 44, w - 24, 120};
        DrawTextW(dc, speech.c_str(), -1, &area, DT_WORDBREAK | DT_NOPREFIX);
        SelectObject(dc, old);
        DeleteObject(font);
    }
    const int x = speech.empty() ? 14 : w - 142;
    const int y = speech.empty() ? 11 : 114;
    RECT key{x, y, x + 32, y + 30};
    Fill(dc, key, white);
    Text(dc, key, L"E", 18, black);
    Text(dc, {x + 44, y, w - 8, y + 30}, prompt, 18, white, DT_LEFT);
}

void Interface::DrawSkills(HDC dc) const {
    constexpr auto violet = RGB(192, 154, 255);
    constexpr auto learned = RGB(97, 228, 199);
    Frame(dc, {0, 0, width, height}, white);
    Text(dc, {24, 6, width, 54}, L"Прокачка   /   Уровень " + std::to_wstring(stats.level), 23, white, DT_LEFT);
    Text(dc, {0, 6, width - 24, 54}, std::to_wstring(stats.Points()) + L" СП", 23, violet, DT_RIGHT);
    for (int i = 0; i < PerkCount; ++i) {
        const RECT r = Row(i);
        for (int j = 0; j < i; ++j) {
            if (!(Tree[i].requiresMask & Bit(Perk(j)))) continue;
            const auto parent = Row(j);
            const int a = (parent.left + parent.right) / 2, b = (r.left + r.right) / 2;
            const int mid = (parent.bottom + r.top) / 2;
            const auto color = stats.Has(Perk(j)) ? learned : muted;
            Fill(dc, {a-1, parent.bottom, a+1, mid+1}, color);
            Fill(dc, {std::min(a,b)-1, mid-1, std::max(a,b)+1, mid+1}, color);
            Fill(dc, {b-1, mid, b+1, r.top}, color);
        }
    }
    for (int i = 0; i < PerkCount; ++i) {
        const auto& node = Tree[i];
        RECT r = Row(i);
        const bool owned = stats.Has(Perk(i));
        const bool ready = stats.Unlocked(Perk(i));
        const auto color = owned ? learned : ready ? violet : muted;
        if (selection == i) Fill(dc, r, white);
        else Frame(dc, r, color);
        const auto ink = selection == i ? black : ready || owned ? white : RGB(165,165,175);
        r.left += 12;
        r.right -= 12;
        Text(dc, r, node.name, width >= 660 ? 18 : 15, ink, DT_LEFT);
        Text(dc, r, owned ? L"Взято" : std::to_wstring(node.tier) + L" СП",
            15, selection == i ? black : color, DT_RIGHT);
    }
    const auto p = SelectedPerk();
    const auto& node = Tree[p];
    Text(dc, {8, height-91, width-8, height-60}, node.description, 16, white);
    const auto hint = stats.Has(p) ? L"Изучено" :
        !stats.Unlocked(p) ? L"Изучи предыдущие перки" : stats.Points() < node.tier ? L"Не хватает СП" : L"Enter или ЛКМ — изучить";
    Text(dc, {8, height-58, width-8, height-14},
        L"Тир " + std::to_wstring(node.tier) + L"     /     " + hint + L"     /     Tab или Esc — назад", 16, violet);
}

void Interface::DrawHud(HDC dc) const {
    Frame(dc, {6, 6, 78, 78}, white);
    if (portrait) {
        Gdiplus::Graphics graphics(dc);
        graphics.SetInterpolationMode(Gdiplus::InterpolationModeNearestNeighbor);
        graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
        // Вырезаем лицо из первого кадра idle_south, один исходный пиксель занимает 4×4.
        graphics.DrawImage(portrait->image.get(), Gdiplus::Rect(10, 10, 64, 64), 16, 7, 16, 16, Gdiplus::UnitPixel);
    }
    const RECT badge{52, 52, 84, 84};
    Frame(dc, badge, white);
    Text(dc, badge, std::to_wstring(stats.level), stats.level > 99 ? 13 : 18, white);
    Frame(dc, {96, 12, 290, 34}, white);
    const int length = MulDiv(186, std::clamp(stats.health, 0, stats.maxHealth), stats.maxHealth);
    Fill(dc, {100, 16, 100 + length, 30}, RGB(218, 38, 51));
    Frame(dc, {96, 39, 290, 55}, white);
    Fill(dc, {100, 43, 100 + long(186 * stats.psi / stats.MaxPsi()), 51}, RGB(159, 83, 242));
    for (int i = 0; i < 2; ++i) {
        const int y = height - 88 + 44 * i;
        const auto color = i ? RGB(83,203,255) : RGB(255,209,59);
        if (i) Icon(dc, 10, y+8, 3, color, {"  #  "," ### ","#####","#####"," ### ","  #  "});
        else Icon(dc, 9, y+9, 3, color, {" #### ","######","## ###","## ###","######"," #### "});
        Text(dc, {30,y,89,y+37}, std::to_wstring(std::popcount(i ? stats.shards : stats.coins)) +
             (i ? L"/3" : L"/9"), 18, white);
    }
    const int earned = std::min(MaxPoints,stats.level-1);
    const auto xp = earned==MaxPoints ? std::wstring(L"МАКС") :
        std::to_wstring(stats.experience-ExperienceFor(earned)) + L"/" + std::to_wstring(60+2*earned);
    Text(dc,{94,88,289,107},L"Опыт  " + xp,15,RGB(255,215,106));
    if (!location.empty()) Text(dc,{225,59,297,87},location,15,white);
    const int base = height - 94;
    if (stats.notice) {
        Text(dc, {0, base-56, width, base-32}, L"Получен новый уровень!", 18, RGB(255, 215, 106));
        Text(dc, {0, base-32, width, base-5}, L"Нажмите TAB для прокачки", 17, white);
    }
    for (int i = 0; i < static_cast<int>(stats.eyes.size()); ++i) {
        EyeIcon(dc, 98 + (i % 8) * 24, 65 + (i / 8) * 24, stats.eyes[i],
            i != active ? white : blue ? RGB(0, 174, 255) : RGB(255, 35, 54));
    }
}

void Interface::Paint(HDC target) {
    buffer.Paint(target, width, height, [&](HDC dc) {
        Fill(dc, {0, 0, width, height}, black);
        if (panel == Panel::Hud) DrawHud(dc);
        else if (panel == Panel::Skills) DrawSkills(dc);
        else DrawMenu(dc);
    });
}
