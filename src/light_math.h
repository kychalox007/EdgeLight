#pragma once

#include <algorithm>
#include <cstdint>
#include <limits>

namespace light {

struct Settings {
    int brightness = 75;
    int widthPercent = 3;
    int tone = 1;
    bool allMonitors = false;
    bool hideUnderCursor = true;
    bool laptopBoost = false;
};

struct Point {
    int x;
    int y;
};

struct HoverCutout {
    bool visible;
    int centerX;
    int centerY;
    int radius;
};

inline Settings Normalize(Settings value) {
    value.brightness = std::clamp(value.brightness, 10, 100);
    value.widthPercent = std::clamp(value.widthPercent, 1, 12);
    value.tone = std::clamp(value.tone, 0, 2);
    return value;
}

struct Rgb {
    int r;
    int g;
    int b;
};

inline Rgb LightColor(const Settings& value) {
    const Settings settings = Normalize(value);
    constexpr Rgb tones[] = {
        {255, 221, 180},
        {255, 244, 229},
        {224, 239, 255},
    };
    const Rgb color = tones[settings.tone];
    const auto scale = [brightness = settings.brightness](int channel) {
        return (channel * brightness + 50) / 100;
    };
    return {scale(color.r), scale(color.g), scale(color.b)};
}

inline int BorderPixels(int width, int height, int percentage) {
    const int shortSide = std::min(width, height);
    if (shortSide < 3) return 0;
    const int percent = std::clamp(percentage, 1, 12);
    // Widen before multiplying: malformed or unusual display sizes must not overflow.
    const auto scaled = static_cast<std::int64_t>(shortSide) * percent / 100;
    return static_cast<int>(std::clamp<std::int64_t>(scaled, 1, (shortSide - 1) / 2));
}

inline int HoverRadius(int borderPixels, int dpi = 96) {
    // Invalid DPI falls back to the Windows default; cap implausible values.
    const int normalizedDpi = std::clamp(dpi > 0 ? dpi : 96, 48, 960);
    const std::int64_t margin = (48LL * normalizedDpi + 48) / 96;
    const std::int64_t radius = std::max(0, borderPixels) + margin;
    return static_cast<int>(std::clamp<std::int64_t>(
        radius, 1, std::numeric_limits<int>::max()));
}

}  // namespace light
