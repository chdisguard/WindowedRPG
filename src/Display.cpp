#include "Display.h"

#include <algorithm>
#include <tuple>

namespace {
    bool Matches(const DEVMODEW& mode, const Settings& settings) {
        return mode.dmPelsWidth == static_cast<DWORD>(settings.width) &&
               mode.dmPelsHeight == static_cast<DWORD>(settings.height);
    }
}

Display::Display(HMONITOR monitor) {
    MONITORINFOEXW info{};
    info.cbSize = sizeof(info);
    desktop.dmSize = sizeof(desktop);
    if (!GetMonitorInfoW(monitor, &info) ||
        !EnumDisplaySettingsW(info.szDevice, ENUM_CURRENT_SETTINGS, &desktop)) {
        return;
    }
    device = info.szDevice;
    DEVMODEW mode{};
    mode.dmSize = sizeof(mode);
    for (DWORD i = 0; EnumDisplaySettingsW(device.c_str(), i, &mode); ++i) {
        if (mode.dmBitsPerPel == desktop.dmBitsPerPel && mode.dmDisplayOrientation == desktop.dmDisplayOrientation &&
            mode.dmPelsWidth >= 640 && mode.dmPelsHeight >= 480 && !(mode.dmDisplayFlags & DM_INTERLACED)) {
            modes.push_back(mode);
        }
    }

    // Для каждого разрешения оставляем частоту, ближайшую к привычной для игрока.
    auto order = [&](const DEVMODEW& m) {
        const int difference = static_cast<int>(m.dmDisplayFrequency) - static_cast<int>(desktop.dmDisplayFrequency);
        return std::tuple(m.dmPelsWidth, m.dmPelsHeight, std::abs(difference));
    };
    std::sort(modes.begin(), modes.end(), [&](const auto& a, const auto& b) { return order(a) < order(b); });
    auto sameSize = [](const auto& a, const auto& b) {
        return a.dmPelsWidth == b.dmPelsWidth && a.dmPelsHeight == b.dmPelsHeight;
    };
    modes.erase(std::unique(modes.begin(), modes.end(), sameSize), modes.end());
}

Display::~Display() {
    if (changed) {
        Apply({});
    }
}

void Display::Cycle(Settings& settings, int step) const {
    // Нулевой пункт возвращает исходный режим рабочего стола.
    int index = 0;
    for (size_t i = 0; i < modes.size(); ++i) {
        if (Matches(modes[i], settings)) {
            index = static_cast<int>(i) + 1;
        }
    }
    const int count = static_cast<int>(modes.size()) + 1;
    index = (index + step + count) % count;
    settings.width = index ? modes[index - 1].dmPelsWidth : 0;
    settings.height = index ? modes[index - 1].dmPelsHeight : 0;
}

std::wstring Display::Label(const Settings& settings) const {
    if (!settings.width) {
        return L"Системное";
    }
    return std::to_wstring(settings.width) + L" × " + std::to_wstring(settings.height);
}

bool Display::Apply(const Settings& settings) {
    DEVMODEW mode = desktop;
    if (settings.width) {
        auto it = std::find_if(modes.begin(), modes.end(), [&](const auto& m) { return Matches(m, settings); });
        if (it == modes.end()) {
            return false;
        }
        mode = *it;
    } else if (!changed) {
        return true;
    }
    // Не записываем игровой режим в системные настройки рабочего стола.
    mode.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_DISPLAYFREQUENCY | DM_BITSPERPEL;
    if (ChangeDisplaySettingsExW(device.c_str(), &mode, nullptr, CDS_TEST, nullptr) != DISP_CHANGE_SUCCESSFUL ||
        ChangeDisplaySettingsExW(device.c_str(), &mode, nullptr, CDS_FULLSCREEN, nullptr) != DISP_CHANGE_SUCCESSFUL) {
        return false;
    }
    changed = settings.width != 0;
    return true;
}
