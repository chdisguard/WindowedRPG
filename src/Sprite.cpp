#include "Sprite.h"

#include <algorithm>
#include <stdexcept>

namespace {
    // Запоминаем непрозрачные отрезки каждой строки один раз при загрузке GIF.
    std::vector<RECT> ReadSilhouette(Gdiplus::Bitmap& image) {
        std::vector<RECT> runs;
        const int width = image.GetWidth();
        const int height = image.GetHeight();
        for (int y = 0; y < height; ++y) {
            int start = -1;
            for (int x = 0; x <= width; ++x) {
                Gdiplus::Color pixel;
                const bool visible = x < width && image.GetPixel(x, y, &pixel) == Gdiplus::Ok && pixel.GetA() > 0;
                if (visible && start < 0) {
                    start = x;
                } else if (!visible && start >= 0) {
                    runs.push_back({start, y, x, y + 1});
                    start = -1;
                }
            }
        }
        return runs;
    }
}

const SpriteClip& SpriteLibrary::Load(const std::wstring& path) {
    if (auto found = clips.find(path); found != clips.end()) {
        return found->second;
    }

    Gdiplus::Bitmap source(path.c_str());
    if (source.GetLastStatus() != Gdiplus::Ok) {
        throw std::runtime_error("Failed to load sprite");
    }

    // У PNG один кадр, у GIF читаем все кадры и их собственные задержки.
    GUID dimension = Gdiplus::FrameDimensionTime;
    const UINT frameCount = std::max(1u, source.GetFrameCount(&dimension));
    std::vector<float> delays(frameCount, 0.1f);
    const UINT propertySize = source.GetPropertyItemSize(PropertyTagFrameDelay);
    if (propertySize > 0) {
        std::vector<BYTE> buffer(propertySize);
        auto* property = reinterpret_cast<Gdiplus::PropertyItem*>(buffer.data());
        if (source.GetPropertyItem(PropertyTagFrameDelay, propertySize, property) == Gdiplus::Ok &&
            property->value && property->type == PropertyTagTypeLong) {
            const auto* values = static_cast<const ULONG*>(property->value);
            for (UINT i = 0; i < frameCount && i < property->length / sizeof(ULONG); ++i) {
                // GIF хранит задержку в сотых долях секунды.
                if (values[i] > 0) {
                    delays[i] = static_cast<float>(values[i]) / 100.0f;
                }
            }
        }
    }

    SpriteClip clip;
    const int width = static_cast<int>(source.GetWidth());
    const int height = static_cast<int>(source.GetHeight());
    for (UINT i = 0; i < frameCount; ++i) {
        if (frameCount > 1 && source.SelectActiveFrame(&dimension, i) != Gdiplus::Ok) {
            throw std::runtime_error("Failed to select GIF frame");
        }

        // Копируем кадр отдельно, чтобы разные персонажи могли играть один GIF независимо.
        auto image = std::make_unique<Gdiplus::Bitmap>(width, height, PixelFormat32bppARGB);
        Gdiplus::Graphics graphics(image.get());
        graphics.SetCompositingMode(Gdiplus::CompositingModeSourceCopy);
        graphics.Clear(Gdiplus::Color(0, 0, 0, 0));
        if (graphics.DrawImage(&source, 0, 0, width, height) != Gdiplus::Ok) {
            throw std::runtime_error("Failed to copy sprite frame");
        }
        graphics.Flush(Gdiplus::FlushIntentionSync);
        auto silhouette = ReadSilhouette(*image);
        RECT bounds{};
        for (const RECT& run : silhouette) {
            UnionRect(&bounds, &bounds, &run);
        }
        clip.push_back({std::move(image), delays[i], std::move(silhouette), bounds});
    }

    return clips.emplace(path, std::move(clip)).first->second;
}

void Sprite::SetClip(const SpriteClip& newClip) {
    if (clip == &newClip) {
        return;
    }
    clip = &newClip;
    frame = 0;
    elapsed = 0;
}

void Sprite::Update(float dt) {
    flashTime = std::max(0.f, flashTime - dt);
    if (!clip || clip->size() < 2) {
        return;
    }
    elapsed += dt;
    while (elapsed >= (*clip)[frame].duration) {
        elapsed -= (*clip)[frame].duration;
        frame = (frame + 1) % clip->size();
    }
}

void Sprite::Draw(Gdiplus::Graphics& graphics, const Gdiplus::Rect& rectangle) const {
    if (!clip || clip->empty()) {
        return;
    }
    auto* image = (*clip)[frame].image.get();
    if (flashTime > 0) {
        // Осветляем только этот экземпляр. Альфа и общие кадры библиотеки не меняются.
        const float white = 0.95f * flashTime * flashTime * flashTime;
        const float base = 1.f - white;
        Gdiplus::ColorMatrix tint = {{
            {base, 0, 0, 0, 0}, {0, base, 0, 0, 0}, {0, 0, base, 0, 0},
            {0, 0, 0, 1, 0}, {white, white, white, 0, 1}
        }};
        Gdiplus::ImageAttributes effect;
        effect.SetColorMatrix(&tint);
        graphics.DrawImage(image, rectangle, 0, 0, image->GetWidth(), image->GetHeight(),
            Gdiplus::UnitPixel, &effect);
        return;
    }
    graphics.DrawImage(image, rectangle, 0, 0,
        static_cast<int>(image->GetWidth()), static_cast<int>(image->GetHeight()), Gdiplus::UnitPixel);
}
