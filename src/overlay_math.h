#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace light {

struct RectI {
    int left;
    int top;
    int right;
    int bottom;
};

// Rectangles use exclusive right/bottom edges. A center pixel remains uncovered.
inline std::vector<RectI> OverlayTiles(int width, int height, int extent) {
    if (width < 3 || height < 3 || extent <= 0) return {};
    const int edge = std::min(extent, (std::min(width, height) - 1) / 2);
    return {
        {0, 0, width, edge},
        {0, height - edge, width, height},
        {0, edge, edge, height - edge},
        {width - edge, edge, width, height - edge},
    };
}

namespace overlay_detail {
inline double Smoothstep(double value) {
    const double t = std::clamp(value, 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}
}  // namespace overlay_detail

// Soft light around a rounded rectangular inner cutout. To cover the corner
// glow, tile with extent >= borderPixels + max(0, cornerRadius).
inline std::uint8_t FrameAlpha(int x, int y, int width, int height,
                               int borderPixels, int cornerRadius, int brightness) {
    if (width < 3 || height < 3 || x < 0 || y < 0 || x >= width || y >= height ||
        borderPixels <= 0 || brightness <= 0) return 0;
    const int border = std::min(borderPixels, (std::min(width, height) - 1) / 2);
    const double halfWidth = (static_cast<double>(width) - 1.0) / 2.0;
    const double halfHeight = (static_cast<double>(height) - 1.0) / 2.0;
    const double radius = std::min(static_cast<double>(std::max(0, cornerRadius)),
                                  std::floor(std::min(halfWidth, halfHeight) - border));
    const double qx = std::abs(static_cast<double>(x) - halfWidth) -
                      (halfWidth - border - radius);
    const double qy = std::abs(static_cast<double>(y) - halfHeight) -
                      (halfHeight - border - radius);
    // Rounded-rectangle SDF: avoid sqrt for the long straight portions.
    double distance;
    if (qx > 0.0 && qy > 0.0) distance = std::sqrt(qx * qx + qy * qy) - radius;
    else distance = std::max(qx, qy) - radius;
    if (distance <= 0.0) return 0;
    const double opacity = 230.0 * std::min(brightness, 100) / 100.0;
    return static_cast<std::uint8_t>(std::lround(
        opacity * overlay_detail::Smoothstep(distance / border)));
}

// A multiplier for local hover fading. The full-strength core has radius r;
// the multiplier returns smoothly to 255 over the next feather pixels.
inline std::uint8_t HoverAlpha(int x, int y, double cursorX, double cursorY,
                               int radius, int feather, double strength) {
    if (radius <= 0 || strength <= 0.0 || !std::isfinite(strength) ||
        !std::isfinite(cursorX) || !std::isfinite(cursorY)) return 255;
    strength = std::min(strength, 1.0);
    const double dx = static_cast<double>(x) - cursorX;
    const double dy = static_cast<double>(y) - cursorY;
    const double distance = std::hypot(dx, dy);
    double recovery = 0.0;
    if (distance > radius) {
        if (feather <= 0) return 255;
        recovery = overlay_detail::Smoothstep((distance - radius) / feather);
    }
    return static_cast<std::uint8_t>(std::lround(
        255.0 * (1.0 - strength * (1.0 - recovery))));
}

// Only points inside the monitor can trigger hover. approach adds a small
// advance margin without changing the rendered perimeter's actual thickness.
inline bool NearFrame(int x, int y, int width, int height, int extent, int approach) {
    if (width <= 0 || height <= 0 || x < 0 || y < 0 || x >= width || y >= height)
        return false;
    const std::int64_t reach = static_cast<std::int64_t>(std::max(0, extent)) +
                               std::max(0, approach);
    const int distance = std::min({x, y, width - 1 - x, height - 1 - y});
    return static_cast<std::int64_t>(distance) < reach;
}

// 0xAARRGGBB yields BGRA bytes in the little-endian DIB used by Windows.
inline std::uint32_t PremultipliedPixel(int r, int g, int b, std::uint8_t alpha) {
    const auto premultiply = [alpha](int value) -> std::uint32_t {
        return static_cast<std::uint32_t>((std::clamp(value, 0, 255) * alpha + 127) / 255);
    };
    return (static_cast<std::uint32_t>(alpha) << 24) |
           (premultiply(r) << 16) | (premultiply(g) << 8) | premultiply(b);
}

}  // namespace light
