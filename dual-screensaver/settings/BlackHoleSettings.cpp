#include "BlackHoleSettings.h"
#include "BlackHoleLens.h"
#include <vector>

constexpr float DEFAULT_BLACK_HOLE_SIZE = 1.0f;
constexpr float DEFAULT_BLACK_HOLE_SPEED = 1.0f;
constexpr int DEFAULT_BLACK_HOLE_COLOR = BLACK_HOLE_ORANGE;
constexpr int DEFAULT_BLACK_HOLE_INTERVAL = 20;

float g_BlackHoleSize = DEFAULT_BLACK_HOLE_SIZE;
float g_BlackHoleSpeed = DEFAULT_BLACK_HOLE_SPEED;
int g_BlackHoleColor = DEFAULT_BLACK_HOLE_COLOR;
bool g_BlackHoleSwallow = true;
int g_BlackHoleInterval = DEFAULT_BLACK_HOLE_INTERVAL;

namespace {
const wchar_t* const kColorNames[BLACK_HOLE_COLOR_COUNT] = {
    L"Orange", L"Blue", L"White", L"Violet"
};
}

std::vector<SettingItem> GetBlackHoleSettings() {
    return {
        { L"BlackHoleSize", L"Size:", SettingType::Float, &g_BlackHoleSize, DEFAULT_BLACK_HOLE_SIZE, 0.5, 2.0, 1,
            L"Size of the hole and the area it bends. Larger ones use more CPU." },
        { L"BlackHoleSpeed", L"Drift Speed:", SettingType::Float, &g_BlackHoleSpeed, DEFAULT_BLACK_HOLE_SPEED, 0.2, 3.0, 1,
            L"How fast the hole moves over the desktop." },
        { L"BlackHoleColor", L"Disk Color:", SettingType::Int, &g_BlackHoleColor, DEFAULT_BLACK_HOLE_COLOR, 0, BLACK_HOLE_COLOR_COUNT - 1, 0,
            L"Color of the glowing disk around the hole.", kColorNames, BLACK_HOLE_COLOR_COUNT },
        { L"BlackHoleSwallow", L"Swallow the Desktop", SettingType::Bool, &g_BlackHoleSwallow, 1.0, 0, 1, 0,
            L"Let the hole pull in the whole desktop from time to time. Off, it only drifts, which uses the least CPU." },
        { L"BlackHoleInterval", L"Seconds Between Swallows:", SettingType::Int, &g_BlackHoleInterval, DEFAULT_BLACK_HOLE_INTERVAL, 5, 300, 0,
            L"How long the hole drifts before it swallows the desktop." },
    };
}
