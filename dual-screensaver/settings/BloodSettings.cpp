#include "BloodSettings.h"
#include <vector>

constexpr int DEFAULT_BLOOD_COLOR = BLOOD_COLOR_RED;
constexpr int DEFAULT_BLOOD_AMOUNT = 100;
constexpr float DEFAULT_BLOOD_SPEED = 1.0f;
constexpr float DEFAULT_BLOOD_FLOW = 1.0f;
constexpr float DEFAULT_BLOOD_GLOSS = 1.0f;
constexpr float DEFAULT_BLOOD_GRAIN = 1.0f;
constexpr int DEFAULT_BLOOD_OPACITY = 100;
constexpr int DEFAULT_BLOOD_SPLASHES = 3;

int g_BloodColor = DEFAULT_BLOOD_COLOR;
int g_BloodAmount = DEFAULT_BLOOD_AMOUNT;
float g_BloodSpeed = DEFAULT_BLOOD_SPEED;
float g_BloodFlow = DEFAULT_BLOOD_FLOW;
float g_BloodGloss = DEFAULT_BLOOD_GLOSS;
float g_BloodGrain = DEFAULT_BLOOD_GRAIN;
int g_BloodOpacity = DEFAULT_BLOOD_OPACITY;
int g_BloodSplashes = DEFAULT_BLOOD_SPLASHES;
bool g_BloodAvoidWindows = false;

namespace {
const wchar_t* const kColorNames[BLOOD_COLOR_COUNT] = {
    L"Blood Red", L"Dark Crimson", L"Black Ink", L"Toxic Green", L"Royal Blue", L"Violet", L"Molten Gold"
};
}

std::vector<SettingItem> GetBloodSettings() {
    return {
        { L"BloodColor", L"Color:", SettingType::Int, &g_BloodColor, DEFAULT_BLOOD_COLOR, 0, BLOOD_COLOR_COUNT - 1, 0,
            L"Color of the liquid.", kColorNames, BLOOD_COLOR_COUNT },
        { L"BloodAmount", L"Amount (%):", SettingType::Int, &g_BloodAmount, DEFAULT_BLOOD_AMOUNT, 25, 150, 0,
            L"How much liquid is on the screen." },
        { L"BloodSpeed", L"Speed:", SettingType::Float, &g_BloodSpeed, DEFAULT_BLOOD_SPEED, 0.3, 2.5, 1,
            L"How fast the liquid moves." },
        { L"BloodFlow", L"Flow:", SettingType::Float, &g_BloodFlow, DEFAULT_BLOOD_FLOW, 0.0, 2.5, 1,
            L"Strength of the currents that stir the liquid and carry it around the screen. 0 lets it rest." },
        { L"BloodGloss", L"Gloss:", SettingType::Float, &g_BloodGloss, DEFAULT_BLOOD_GLOSS, 0.0, 2.0, 1,
            L"Strength of the reflections on the surface." },
        { L"BloodGrain", L"Grain:", SettingType::Float, &g_BloodGrain, DEFAULT_BLOOD_GRAIN, 0.0, 1.0, 1,
            L"Fine stippled texture that flows with the liquid. 0 makes it smooth." },
        { L"BloodOpacity", L"Opacity (%):", SettingType::Int, &g_BloodOpacity, DEFAULT_BLOOD_OPACITY, 30, 100, 0,
            L"Lower values let the desktop shine through the liquid." },
        { L"BloodSplashes", L"Splashes per Minute:", SettingType::Int, &g_BloodSplashes, DEFAULT_BLOOD_SPLASHES, 0, 10, 0,
            L"How often the liquid bursts apart by itself. 0 keeps it calm." },
        { L"BloodAvoidWindows", L"Avoid Windows", SettingType::Bool, &g_BloodAvoidWindows, 0.0, 0, 1, 0,
            L"Flow around open windows and the taskbar. When they leave too little room, it flows over them." },
    };
}
