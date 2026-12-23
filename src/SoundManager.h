#pragma once

#include <windows.h>
#include <mmsystem.h>
#include <array>
#include <string>

#pragma comment(lib, "winmm.lib")

enum class Sound { Click, Lift, Store, Land, Hit, HeavyHit, Count };

// Из Windowed оставляем только звуковые события. Один канал MCI на каждый эффект.
class SoundManager {
public:
    SoundManager() = default;
    SoundManager(const SoundManager&) = delete;
    SoundManager& operator=(const SoundManager&) = delete;
    ~SoundManager();

    void Initialize(int volume);
    void SetMasterVolume(int volume);
    bool PlayEvent(Sound event);
    bool StartRave();
    void PauseRave(bool pause);
    void StopRave();
    int RavePositionMs() const;
    static constexpr int RaveStartMs = 38000;

private:
    struct RoutedSound {
        std::wstring alias;
        float gain = 1;
    };
    void RegisterEvent(Sound event, const wchar_t* file, float gain);
    bool ApplyPlaybackVolume(const std::wstring& alias, float appliedVolume01) const;
    void ClosePlaybackAlias(const std::wstring& alias);

    std::array<RoutedSound, static_cast<size_t>(Sound::Count)> routes{};
    bool raveActive = false, ravePaused = false;
    float masterVolume01 = 0;
};
