#include "../src/light_math.h"

#include <cassert>
#include <climits>
#include <iostream>

int main() {
    using namespace light;
    const auto defaults = Normalize(Settings{});
    assert(defaults.brightness == 75 && defaults.widthPercent == 3);
    assert(defaults.tone == 1 && !defaults.allMonitors);
    assert(defaults.hideUnderCursor);
    assert(!defaults.laptopBoost);

    const auto low = Normalize({INT_MIN, INT_MIN, INT_MIN, true});
    assert(low.brightness == 10 && low.widthPercent == 1 && low.tone == 0);
    assert(low.allMonitors);
    const auto high = Normalize({INT_MAX, INT_MAX, INT_MAX, false});
    assert(high.brightness == 100 && high.widthPercent == 12 && high.tone == 2);
    const auto flags = Normalize({75, 3, 1, true, false, true});
    assert(flags.allMonitors && !flags.hideUnderCursor && flags.laptopBoost);

    const auto warm = LightColor({100, 8, 0, false});
    assert(warm.r == 255 && warm.g == 221 && warm.b == 180);
    const auto neutral = LightColor({100, 8, 1, false});
    assert(neutral.r == 255 && neutral.g == 244 && neutral.b == 229);
    const auto cool = LightColor({100, 8, 2, false});
    assert(cool.r == 224 && cool.g == 239 && cool.b == 255);
    const auto rounded = LightColor({50, 8, 0, false});
    assert(rounded.r == 128 && rounded.g == 111 && rounded.b == 90);
    const auto corrupt = LightColor({INT_MIN, 8, INT_MAX, false});
    assert(corrupt.r == 22 && corrupt.g == 24 && corrupt.b == 26);

    assert(BorderPixels(1920, 1080, 8) == 86);
    assert(BorderPixels(1080, 1920, 8) == 86);
    assert(BorderPixels(1920, 1080, defaults.widthPercent) == 32);
    assert(BorderPixels(3840, 2160, 12) == 259);
    assert(BorderPixels(1920, 1080, INT_MIN) == 10);
    assert(BorderPixels(1920, 1080, INT_MAX) == 129);
    assert(BorderPixels(INT_MAX, INT_MAX, 12) == 257698037);
    assert(BorderPixels(INT_MIN, INT_MAX, 8) == 0);
    assert(BorderPixels(0, 1080, 8) == 0);
    assert(BorderPixels(1920, 1, 8) == 0);
    assert(BorderPixels(2, 1920, 8) == 0);
    assert(BorderPixels(3, 1920, 12) == 1);

    assert(HoverRadius(86) == 134);
    assert(HoverRadius(86, 144) == 158);
    assert(HoverRadius(86, 192) == 182);
    assert(HoverRadius(86, 0) == 134);
    assert(HoverRadius(86, INT_MIN) == 134);
    assert(HoverRadius(86, INT_MAX) == 566);
    assert(HoverRadius(INT_MIN) == 48);
    assert(HoverRadius(INT_MAX) == INT_MAX);
    assert(HoverRadius(0, 1) >= 1);

    // Every supported thickness leaves an interior pixel even on tiny displays.
    for (int side = 3; side <= 4096; ++side) {
        int previous = 0;
        for (int percent = 1; percent <= 12; ++percent) {
            const int border = BorderPixels(side, side + 1024, percent);
            assert(border >= 1);
            assert(2 * border < side);
            assert(border >= previous);
            assert(HoverRadius(border) >= border);
            previous = border;
        }
    }
    // Brightness never reverses or overflows a color channel.
    for (int tone = 0; tone < 3; ++tone) {
        Rgb previous = LightColor({10, 8, tone, false});
        for (int brightness = 11; brightness <= 100; ++brightness) {
            const Rgb current = LightColor({brightness, 8, tone, false});
            assert(current.r >= previous.r && current.r <= 255);
            assert(current.g >= previous.g && current.g <= 255);
            assert(current.b >= previous.b && current.b <= 255);
            previous = current;
        }
    }
    std::cout << "light_math tests passed\n";
}
