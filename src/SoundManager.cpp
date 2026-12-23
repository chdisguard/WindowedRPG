#include "SoundManager.h"
#include <algorithm>

namespace {
    std::wstring QuoteForMci(const std::wstring& value) {
        std::wstring quoted = L"\"";
        quoted += value;
        quoted += L"\"";
        return quoted;
    }

    DWORD Volume01ToMciLevel(float value01) {
        if (value01 < 0.0f) value01 = 0.0f;
        if (value01 > 1.0f) value01 = 1.0f;
        return static_cast<DWORD>(value01 * 1000.0f + 0.5f);
    }
}

void SoundManager::Initialize(int volume) {
    RegisterEvent(Sound::Click, L"click_002.mp3", 0.45f);
    RegisterEvent(Sound::Lift, L"powerUp2.mp3", 0.42f);
    RegisterEvent(Sound::Store, L"confirmation_002.mp3", 0.55f);
    RegisterEvent(Sound::Land, L"impactWood_medium_001.mp3", 0.7f);
    RegisterEvent(Sound::Hit, L"impactPunch_medium_002.mp3", 0.85f);
    RegisterEvent(Sound::HeavyHit, L"impactPunch_heavy_000.mp3", 1.f);
    if (!mciSendStringW(L"open \"Sounds\\crab_rave.mp3\" alias crab_rave", nullptr, 0, nullptr))
        mciSendStringW(L"set crab_rave time format milliseconds", nullptr, 0, nullptr);
    SetMasterVolume(volume);
}

void SoundManager::RegisterEvent(Sound event, const wchar_t* file, float gain) {
    const auto index = static_cast<size_t>(event);
    auto& route = routes[index];
    if (!route.alias.empty()) return;
    const auto alias = L"wnd_sfx_" + std::to_wstring(index);
    const auto path = std::wstring(L"Sounds\\") + file;
    const auto open = L"open " + QuoteForMci(path) + L" alias " + alias;
    if (mciSendStringW(open.c_str(), nullptr, 0, nullptr) == 0) {
        route = {alias, gain};
    } else {
        OutputDebugStringW((L"Cannot open sound: " + path + L"\n").c_str());
    }
}

void SoundManager::SetMasterVolume(int volume) {
    masterVolume01 = std::clamp(volume, 0, 100) / 100.f;
    ApplyPlaybackVolume(L"crab_rave", masterVolume01 * .65f);
    for (const auto& route : routes) {
        if (!route.alias.empty()) ApplyPlaybackVolume(route.alias, masterVolume01 * route.gain);
    }
}

bool SoundManager::PlayEvent(Sound event) {
    const auto& route = routes.at(static_cast<size_t>(event));
    if (route.alias.empty() || masterVolume01 == 0) return false;
    // Файл уже открыт. Не тратим время на загрузку в кадре попадания.
    const auto play = L"play " + route.alias + L" from 0";
    return mciSendStringW(play.c_str(), nullptr, 0, nullptr) == 0;
}

bool SoundManager::StartRave() {
    // Даже при нулевой громкости позиция дорожки задаёт ритм танца.
    const auto command = L"play crab_rave from " + std::to_wstring(RaveStartMs);
    raveActive = mciSendStringW(command.c_str(), nullptr, 0, nullptr) == 0;
    ravePaused = false;
    return raveActive;
}

void SoundManager::PauseRave(bool pause) {
    if (!raveActive || pause == ravePaused) return;
    if (!mciSendStringW(pause ? L"pause crab_rave" : L"resume crab_rave", nullptr, 0, nullptr))
        ravePaused = pause;
}

void SoundManager::StopRave() {
    if (raveActive) mciSendStringW(L"stop crab_rave", nullptr, 0, nullptr);
    raveActive = ravePaused = false;
}

int SoundManager::RavePositionMs() const {
    wchar_t result[64]{};
    if (!raveActive || mciSendStringW(L"status crab_rave mode", result, 64, nullptr) ||
        !wcscmp(result, L"stopped") || mciSendStringW(L"status crab_rave position", result, 64, nullptr))
        return -1;
    return _wtoi(result);
}

SoundManager::~SoundManager() {
    ClosePlaybackAlias(L"crab_rave");
    for (const auto& route : routes) ClosePlaybackAlias(route.alias);
}

bool SoundManager::ApplyPlaybackVolume(const std::wstring& alias, float appliedVolume01) const {
    if (alias.empty()) {
        return false;
    }

    const std::wstring levelText = std::to_wstring(static_cast<unsigned long long>(Volume01ToMciLevel(appliedVolume01)));

    std::wstring volumeCommand = L"setaudio ";
    volumeCommand += alias;
    volumeCommand += L" volume to ";
    volumeCommand += levelText;

    if (mciSendStringW(volumeCommand.c_str(), nullptr, 0, nullptr) == 0) {
        return true;
    }

    std::wstring leftCommand = L"setaudio ";
    leftCommand += alias;
    leftCommand += L" left volume to ";
    leftCommand += levelText;

    std::wstring rightCommand = L"setaudio ";
    rightCommand += alias;
    rightCommand += L" right volume to ";
    rightCommand += levelText;

    const bool leftOk = (mciSendStringW(leftCommand.c_str(), nullptr, 0, nullptr) == 0);
    const bool rightOk = (mciSendStringW(rightCommand.c_str(), nullptr, 0, nullptr) == 0);
    return leftOk || rightOk;
}

void SoundManager::ClosePlaybackAlias(const std::wstring& alias) {
    if (alias.empty()) {
        return;
    }

    std::wstring stopCommand = L"stop ";
    stopCommand += alias;
    mciSendStringW(stopCommand.c_str(), nullptr, 0, nullptr);

    std::wstring closeCommand = L"close ";
    closeCommand += alias;
    mciSendStringW(closeCommand.c_str(), nullptr, 0, nullptr);
}

