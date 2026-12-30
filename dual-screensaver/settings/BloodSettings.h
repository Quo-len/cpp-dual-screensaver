#pragma once
#include "SettingItem.h"

extern int g_BloodColor;
extern int g_BloodAmount;
extern float g_BloodSpeed;
extern float g_BloodFlow;
extern float g_BloodGloss;
extern float g_BloodGrain;
extern int g_BloodOpacity;
extern int g_BloodSplashes;
extern bool g_BloodAvoidWindows;

enum BloodColor : int {
    BLOOD_COLOR_RED = 0,
    BLOOD_COLOR_CRIMSON,
    BLOOD_COLOR_INK,
    BLOOD_COLOR_GREEN,
    BLOOD_COLOR_BLUE,
    BLOOD_COLOR_VIOLET,
    BLOOD_COLOR_GOLD,
    BLOOD_COLOR_COUNT
};

std::vector<SettingItem> GetBloodSettings();
