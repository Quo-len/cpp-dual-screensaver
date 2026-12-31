#pragma once
#include "SettingItem.h"

extern float g_BlackHoleSize;
extern float g_BlackHoleSpeed;
extern int g_BlackHoleColor; // a BlackHoleColor
extern bool g_BlackHoleSwallow;
extern int g_BlackHoleInterval; // seconds

std::vector<SettingItem> GetBlackHoleSettings();
