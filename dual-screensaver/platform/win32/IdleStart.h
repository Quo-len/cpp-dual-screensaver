#pragma once
#include <cstdint>

// The scheduled task starts the saver when Windows thinks the PC is idle, which can be earlier than
// the user wants and while a video plays. So the saver looks again before it shows itself.

struct IdleState {
	uint32_t idleMs = 0;   // since the last input
	uint32_t wantedMs = 0; // the time the user chose
	bool inputSince = false; // the user came back after the task started the saver
	bool busy = false;     // a video, game or presentation is on
	bool locked = false;
};

enum class IdleDecision { Show, Wait, Quit };

inline IdleDecision DecideIdleStart(const IdleState& s)
{
	if (s.inputSince || s.locked) return IdleDecision::Quit;
	if (s.idleMs < s.wantedMs) return IdleDecision::Wait;
	return s.busy ? IdleDecision::Quit : IdleDecision::Show;
}

// Returns true once the saver should show, false when it should not.
bool WaitForIdleStart(int minutes);
