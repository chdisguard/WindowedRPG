#pragma once

#include <windows.h>
#include <gdiplus.h>

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

struct SpriteFrame {
    std::unique_ptr<Gdiplus::Bitmap> image;
    float duration = 0.1f;
    std::vector<RECT> silhouette;
    RECT bounds{};
};

using SpriteClip = std::vector<SpriteFrame>;

class SpriteLibrary {
public:
    const SpriteClip& Load(const std::wstring& path);

private:
    std::unordered_map<std::wstring, SpriteClip> clips;
};

class Sprite {
public:
    void SetClip(const SpriteClip& newClip);
    void Update(float dt);
    void SetFrame(size_t index) { frame = index % clip->size(); elapsed = 0; }
    void ClearFlash() { flashTime = 0; }
    void Flash() { flashTime = 1.f; }
    float FlashTime() const { return flashTime; }
    const SpriteFrame& CurrentFrame() const { return clip->at(frame); }
    void Draw(Gdiplus::Graphics& graphics, const Gdiplus::Rect& rectangle) const;

private:
    const SpriteClip* clip = nullptr;
    size_t frame = 0;
    float elapsed = 0;
    float flashTime = 0;
};
