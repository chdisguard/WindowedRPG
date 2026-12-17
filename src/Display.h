#pragma once

#include "Progress.h"

// Режимы только того монитора, на котором запустили игру.
class Display {
public:
    explicit Display(HMONITOR monitor);
    ~Display();

    void Cycle(Settings& settings, int step) const;
    bool Apply(const Settings& settings);
    std::wstring Label(const Settings& settings) const;

private:
    std::wstring device;
    DEVMODEW desktop{};
    std::vector<DEVMODEW> modes;
    bool changed = false;
};
