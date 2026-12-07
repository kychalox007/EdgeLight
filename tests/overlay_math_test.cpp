#include "../src/overlay_math.h"

#include <cassert>
#include <climits>
#include <iostream>
#include <limits>

namespace {
bool Contains(const light::RectI& rect, int x, int y) {
    return x >= rect.left && x < rect.right && y >= rect.top && y < rect.bottom;
}
}

int main() {
    using namespace light;
    assert(OverlayTiles(-1, 100, 10).empty());
    assert(OverlayTiles(100, 0, 10).empty());
    assert(OverlayTiles(100, 100, 0).empty());
    assert(OverlayTiles(2, 100, 10).empty());
    for (int width : {3, 4, 7, 20, 200}) {
        for (int height : {3, 4, 11, 80, 120}) {
            for (int extent : {1, 3, 20, INT_MAX}) {
                const auto tiles = OverlayTiles(width, height, extent);
                assert(tiles.size() == 4);
                const int edge = std::min(extent, (std::min(width, height) - 1) / 2);
                for (int y = 0; y < height; ++y) {
                    for (int x = 0; x < width; ++x) {
                        int count = 0;
                        for (const auto& tile : tiles) count += Contains(tile, x, y);
                        const bool perimeter = x < edge || y < edge ||
                            x >= width - edge || y >= height - edge;
                        assert(count == (perimeter ? 1 : 0));
                    }
                }
            }
        }
    }
    const auto huge = OverlayTiles(INT_MAX, INT_MAX, INT_MAX);
    assert(huge.size() == 4);
    for (const auto& tile : huge) {
        assert(tile.left >= 0 && tile.top >= 0);
        assert(tile.right <= INT_MAX && tile.bottom <= INT_MAX);
        assert(tile.right > tile.left && tile.bottom > tile.top);
        assert(!Contains(tile, INT_MAX / 2, INT_MAX / 2));
    }

    assert(FrameAlpha(-1, 0, 200, 120, 12, 16, 100) == 0);
    assert(FrameAlpha(200, 0, 200, 120, 12, 16, 100) == 0);
    assert(FrameAlpha(0, 0, INT_MIN, 120, 12, 16, 100) == 0);
    assert(FrameAlpha(100, 60, 200, 120, 12, 16, 100) == 0);
    assert(FrameAlpha(0, 60, 200, 120, 12, 16, 100) == 230);
    assert(FrameAlpha(0, 60, 200, 120, 12, 16, 0) == 0);
    assert(FrameAlpha(0, 60, 200, 120, 0, 16, 100) == 0);
    int previous = 256;
    for (int x = 0; x <= 12; ++x) {
        const int alpha = FrameAlpha(x, 60, 200, 120, 12, 16, 100);
        assert(alpha <= previous);
        assert(alpha == FrameAlpha(199 - x, 60, 200, 120, 12, 16, 100));
        previous = alpha;
    }
    assert(previous == 0);
    assert(FrameAlpha(22, 22, 200, 120, 20, 0, 100) == 0);
    assert(FrameAlpha(22, 22, 200, 120, 20, 20, 100) > 0);
    const auto tiles = OverlayTiles(200, 120, 12 + 16);
    for (int y = 0; y < 120; ++y) {
        for (int x = 0; x < 200; ++x) {
            const auto alpha = FrameAlpha(x, y, 200, 120, 12, 16, 100);
            assert(alpha <= 230);
            if (alpha != 0) {
                bool covered = false;
                for (const auto& tile : tiles) covered = covered || Contains(tile, x, y);
                assert(covered);
            }
        }
    }
    for (int size = 1; size < 30; ++size)
        assert(FrameAlpha(size / 2, size / 2, size, size, INT_MAX, INT_MAX, 100) == 0);
    assert(FrameAlpha(0, 0, INT_MAX, INT_MAX, INT_MAX, INT_MAX, INT_MAX) <= 230);
    previous = -1;
    for (int brightness = 0; brightness <= 100; ++brightness) {
        const int alpha = FrameAlpha(2, 60, 200, 120, 12, 16, brightness);
        assert(alpha >= previous);
        previous = alpha;
    }

    assert(HoverAlpha(10, 20, 10, 20, 30, 15, 1) == 0);
    assert(HoverAlpha(40, 20, 10, 20, 30, 15, 1) == 0);
    assert(HoverAlpha(55, 20, 10, 20, 30, 15, 1) == 255);
    assert(HoverAlpha(199, 60, 0, 60, 30, 15, 1) == 255);
    assert(HoverAlpha(10, 20, 10, 20, 30, 15, 0) == 255);
    assert(HoverAlpha(10, 20, 10, 20, 30, 15, 0.5) == 128);
    assert(HoverAlpha(10, 20, 10, 20, -1, 15, 1) == 255);
    assert(HoverAlpha(10, 20, std::numeric_limits<double>::infinity(), 20, 30, 15, 1) == 255);
    assert(HoverAlpha(10, 20, 10, 20, 30, 15, std::numeric_limits<double>::quiet_NaN()) == 255);
    previous = -1;
    for (int distance = 0; distance <= 50; ++distance) {
        const int alpha = HoverAlpha(distance, 0, 0, 0, 30, 15, 1);
        assert(alpha >= previous);
        assert(alpha == HoverAlpha(0, distance, 0, 0, 30, 15, 1));
        previous = alpha;
    }
    assert(HoverAlpha(INT_MAX, INT_MIN, INT_MIN, INT_MAX, INT_MAX, INT_MAX, 1) == 255);

    assert(NearFrame(0, 60, 200, 120, 12, 8));
    assert(NearFrame(19, 60, 200, 120, 12, 8));
    assert(!NearFrame(20, 60, 200, 120, 12, 8));
    assert(!NearFrame(100, 60, 200, 120, 12, 8));
    assert(!NearFrame(-1, 60, 200, 120, INT_MAX, INT_MAX));
    assert(!NearFrame(200, 60, 200, 120, INT_MAX, INT_MAX));
    assert(!NearFrame(0, 0, -1, -1, INT_MAX, INT_MAX));
    assert(NearFrame(INT_MAX / 2, INT_MAX / 2, INT_MAX, INT_MAX, INT_MAX, INT_MAX));

    assert(PremultipliedPixel(255, 128, 0, 255) == 0xFFFF8000U);
    assert(PremultipliedPixel(255, 128, 0, 128) == 0x80804000U);
    assert(PremultipliedPixel(INT_MAX, INT_MIN, 128, 0) == 0);
    for (int alpha = 0; alpha <= 255; ++alpha) {
        const auto pixel = PremultipliedPixel(255, 192, 128, static_cast<std::uint8_t>(alpha));
        assert((pixel >> 24) == static_cast<unsigned>(alpha));
        assert(((pixel >> 16) & 255) <= static_cast<unsigned>(alpha));
        assert(((pixel >> 8) & 255) <= static_cast<unsigned>(alpha));
        assert((pixel & 255) <= static_cast<unsigned>(alpha));
    }
    std::cout << "overlay_math tests passed\n";
}
