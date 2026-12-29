#pragma once
#include "ScreenData.h"

// The desktop behind transparent savers: the page's screenshot of one (web/desktop.js), given
// to savers through the ScreenData fields the Windows host fills from the live desktop.

// Sets the windows, taskbar and obstacles; clears them when there is no desktop of this size.
void ApplyDesktop(ScreenData& data, int width, int height);

// Answers desktopCopyRequests with pixels of the screenshot.
void ServeDesktopCopies(ScreenData& data);
