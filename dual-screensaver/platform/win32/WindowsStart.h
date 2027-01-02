#pragma once
#include <string>

// How Windows starts the saver. The settings window, Setup and the uninstaller all go through here.
namespace activation {

enum class StartMode {
	Off,
	Screensaver, // the one selected in Windows; runs on an empty desktop of its own
	Task         // a scheduled task on idle; runs over the user's windows
};

constexpr int LEAST_MINUTES = 1;
constexpr int MOST_MINUTES = 120;

struct Choice {
	StartMode mode = StartMode::Off;
	int minutes = 5;
	bool lock = false; // ask for sign-in afterwards
	bool operator==(const Choice&) const = default;
};

// What is set up in Windows right now, also when it was changed outside of DualSaver.
Choice Read();

// Turning one way on turns the other off. Any way but Off replaces the selected screensaver, which
// Off brings back unless the user has selected yet another one. False when Windows refused, and always
// in the portable version: deleting its folder must not leave anything behind.
bool Apply(const Choice& choice);

// Closes every running saver of this file's folder, and its settings windows only when asked to.
void CloseRunning(bool settingsToo);

// The folder Setup installed into, if it is still there, or else that of this program.
std::wstring ProgramFolder();

} // namespace activation
