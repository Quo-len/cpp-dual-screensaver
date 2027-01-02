#include "IdleStart.h"
#include <windows.h>
#include <powerbase.h>
#include <shellapi.h>
#pragma comment(lib, "powrprof.lib")
#pragma comment(lib, "shell32.lib")

namespace {

DWORD LastInputTick()
{
	LASTINPUTINFO info = { sizeof(info), 0 };
	return GetLastInputInfo(&info) ? info.dwTime : GetTickCount();
}

// The same signals that keep the Windows screensaver away.
bool ScreenInUse()
{
	ULONG state = 0;
	if (CallNtPowerInformation(SystemExecutionState, nullptr, 0, &state, sizeof(state)) == 0 && (state & ES_DISPLAY_REQUIRED)) return true;
	QUERY_USER_NOTIFICATION_STATE shown = QUNS_NOT_PRESENT;
	return SUCCEEDED(SHQueryUserNotificationState(&shown)) &&
	       (shown == QUNS_BUSY || shown == QUNS_RUNNING_D3D_FULL_SCREEN || shown == QUNS_PRESENTATION_MODE);
}

// Only the lock screen's own desktop cannot be opened.
bool ScreenLocked()
{
	HDESK desktop = OpenInputDesktop(0, FALSE, DESKTOP_SWITCHDESKTOP);
	if (!desktop) return true;
	CloseDesktop(desktop);
	return false;
}

} // namespace

bool WaitForIdleStart(int minutes)
{
	const DWORD firstInput = LastInputTick();
	while (true) {
		const DWORD lastInput = LastInputTick();
		const IdleState state = { GetTickCount() - lastInput, static_cast<uint32_t>(minutes) * 60000u,
			lastInput != firstInput, ScreenInUse(), ScreenLocked() };
		const IdleDecision decision = DecideIdleStart(state);
		if (decision != IdleDecision::Wait) return decision == IdleDecision::Show;
		Sleep(1000);
	}
}
