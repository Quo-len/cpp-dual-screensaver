// Win32 entry point: reads the command line, then runs the settings window, the benchmark,
// the golden-frame check, the Control Panel preview or the fullscreen saver (see host/).
#include "framework.h"
#include "host/Host.h"
#include "WindowsStart.h"
#include "ConfigUI.h"
#include "IdleStart.h"
#include "Settings.h"
#include "ScreensaverRegistry.h"
#include "Benchmark.h"
#include "Random.h"
#include <algorithm>
#include <cwchar>
#include <ctime>
#include <fstream>
#include <initializer_list>
#include <sstream>
#include <vector>
#include <shellapi.h>
#pragma comment(lib, "shell32.lib")

HINSTANCE hInst;
bool g_ShowDebugHUD = false;

namespace {

// True when the command line contains any of `names` (a substring match, like the switches
// Windows and users have always passed: /s, /c, /p 1234, --benchmark 4k).
bool HasArg(const wchar_t* cmdLine, std::initializer_list<const wchar_t*> names)
{
	for (const wchar_t* name : names) {
		if (wcsstr(cmdLine, name)) return true;
	}
	return false;
}

std::string Narrow(const std::wstring& text)
{
	std::string out;
	for (wchar_t c : text) out += c < 0x80 ? static_cast<char>(c) : '?';
	return out;
}

// --golden <file> [--update] [--size 1920x1080] [--frames 600] [savers]: without savers, all are checked or updated.
int RunGoldenFromArgs()
{
	int argc = 0;
	LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
	std::wstring file = L"golden.txt";
	bool update = false;
	bool known = true;
	std::vector<int> modes;
	GoldenRun run;
	for (int i = 1; i < argc; ++i) {
		if (wcscmp(argv[i], L"--golden") == 0 && i + 1 < argc && argv[i + 1][0] != L'-') file = argv[++i];
		else if (wcscmp(argv[i], L"--update") == 0) update = true;
		else if (wcscmp(argv[i], L"--size") == 0 && i + 1 < argc) {
			known = swscanf_s(argv[++i], L"%dx%d", &run.width, &run.height) == 2 && run.width > 0 && run.height > 0 && known;
		}
		else if (wcscmp(argv[i], L"--frames") == 0 && i + 1 < argc) {
			run.frames = _wtoi(argv[++i]);
			known = run.frames >= 30 && known;
		}
		else if (argv[i][0] != L'-') known = ScreensaverRegistry::AddModes(Narrow(argv[i]), modes) && known;
	}
	LocalFree(static_cast<HLOCAL>(argv));
	return known ? RunGolden(file, update, modes, run) : 2;
}

// --benchmark [4k] [long] [visual|live|paced] [transparent] [savers]: words that are none of the options name the
// savers to run, separated by spaces or commas; without any, all run.
int RunBenchmarkFromArgs(const wchar_t* cmdLine)
{
	const std::initializer_list<const wchar_t*> size4K = { L"4k", L"4K", L"2160", L"3840" };
	const std::initializer_list<const wchar_t*> size720 = { L"720" };
	const std::initializer_list<const wchar_t*> show = { L"visual", L"show", L"gui", L"window" };
	const std::initializer_list<const wchar_t*> keying = { L"transparent" };
	const std::initializer_list<const wchar_t*> extended = { L"long" };

	std::vector<int> modes;
	bool live = false;
	bool paced = false;
	std::wistringstream words(cmdLine);
	std::wstring word;
	while (words >> word) {
		if (word == L"paced") {
			paced = true;
			continue;
		}
		if (word == L"live") {
			live = true;
			continue;
		}
		if (word[0] == L'-' || word[0] == L'/' || HasArg(word.c_str(), { L"1080" })) continue;
		if (HasArg(word.c_str(), size4K) || HasArg(word.c_str(), size720) || HasArg(word.c_str(), show) ||
			HasArg(word.c_str(), keying) || HasArg(word.c_str(), extended)) continue;
		const std::string name = Narrow(word);
		if (!ScreensaverRegistry::AddModes(name, modes)) {
			// The report is where the results are read, so an old one must not pass for this run's.
			std::ofstream("benchmark_report.txt") << "Unknown screensaver: " << name << "\n";
			return 2;
		}
	}

	if (paced && (live || HasArg(cmdLine, show))) {
		std::ofstream("benchmark_report.txt") << "Paced runs are headless.\n";
		return 2;
	}
	if (live) {
		if (HasArg(cmdLine, show) || HasArg(cmdLine, keying) || HasArg(cmdLine, size4K) || HasArg(cmdLine, size720)) {
			std::ofstream("benchmark_report.txt") << "Live runs use the current monitors and saved transparency settings.\n";
			return 2;
		}
		RegisterScreenWindowClass(hInst);
		return RunLiveBenchmark(modes, HasArg(cmdLine, extended) ? 50 : 10);
	}
	int width = 1920;
	int height = 1080;
	if (HasArg(cmdLine, size4K)) {
		width = 3840;
		height = 2160;
	}
	else if (HasArg(cmdLine, size720)) {
		width = 1280;
		height = 720;
	}
	const int frames = HasArg(cmdLine, extended) ? 1500 : (paced ? 300 : 75);
	return RunBenchmark(width, height, 25, frames, HasArg(cmdLine, show), HasArg(cmdLine, keying), modes, paced);
}

// /activate task|screensaver|off [minutes]: what Setup calls. Without minutes they stay as they are.
int ActivateFromArgs(std::wistringstream& words)
{
	activation::Choice choice = activation::Read();
	std::wstring mode;
	words >> mode;
	if (mode == L"task") choice.mode = activation::StartMode::Task;
	else if (mode == L"screensaver") choice.mode = activation::StartMode::Screensaver;
	else if (mode == L"off") choice.mode = activation::StartMode::Off;
	else return 2;
	int minutes = 0;
	if (words >> minutes) choice.minutes = std::clamp(minutes, activation::LEAST_MINUTES, activation::MOST_MINUTES);
	return activation::Apply(choice) ? 0 : 1;
}

// "DualScreenSaver matrix" shows one saver on every display and "DualScreenSaver matrix fire"
// one per display; the first two arguments that are not switches are taken as saver names.
void ApplyModeArgs(const wchar_t* cmdLine)
{
	std::wstring copy = cmdLine;
	wchar_t* context = nullptr;
	int ids[2] = { -1, -1 };
	int names = 0;
	for (wchar_t* token = wcstok_s(copy.data(), L" \t", &context); token && names < 2;
		token = wcstok_s(nullptr, L" \t", &context)) {
		if (token[0] == L'/' || token[0] == L'-') continue;
		const ScreensaverDef* def = ScreensaverRegistry::FindByAlias(token);
		ids[names++] = def ? def->id : -1;
	}
	if (names == 0 || ids[0] < 0 || (names == 2 && ids[1] < 0)) return;
	g_ModePrimary = ids[0];
	g_ModeSecondary = names == 2 ? ids[1] : ids[0];
	g_RandomMode = 0;
}

// The Control Panel preview: a child window of the given parent, until the parent closes.
int RunPreview(const wchar_t* cmdLine)
{
	const wchar_t* space = wcschr(cmdLine, L' ');
	if (!space) return 0;
	HWND parent = reinterpret_cast<HWND>(_wcstoui64(space + 1, NULL, 10));
	RECT rc;
	GetClientRect(parent, &rc);
	CreateScreenWindow(rc, true, parent);

	MSG msg;
	while (GetMessage(&msg, nullptr, 0, 0)) {
		TranslateMessage(&msg);
		DispatchMessage(&msg);
	}
	return 0;
}

} // namespace

int APIENTRY wWinMain(_In_ HINSTANCE hInstance, _In_opt_ HINSTANCE, _In_ LPWSTR lpCmdLine, _In_ int)
{
	hInst = hInstance;
	SeedRand((unsigned int)time(NULL));

	std::wistringstream words(lpCmdLine);
	std::wstring command;
	words >> command;
	if (command == L"/activate") return ActivateFromArgs(words);
	if (command == L"/quit") {
		std::wstring what;
		words >> what;
		activation::CloseRunning(what == L"all");
		return 0;
	}
	if (command == L"/status") {
		// For Setup, which can only read an exit code: the mode times 1000 plus the minutes.
		const activation::Choice choice = activation::Read();
		return static_cast<int>(choice.mode) * 1000 + choice.minutes;
	}
	const bool onIdle = command == L"/idle";
	if (onIdle && !WaitForIdleStart(activation::Read().minutes)) return 0;

	// Golden frames use the built-in defaults, never this machine's saved settings.
	if (HasArg(lpCmdLine, { L"--golden" })) return RunGoldenFromArgs();
	LoadSettings();

	if (HasArg(lpCmdLine, { L"/benchmark", L"--benchmark", L"/bench", L"-bench" })) return RunBenchmarkFromArgs(lpCmdLine);
	if (HasArg(lpCmdLine, { L"/debug", L"--debug", L"-debug" })) g_ShowDebugHUD = true;
	const bool force4K = HasArg(lpCmdLine, { L"/4k", L"--4k", L"-4k", L" 4k" });

	ApplyModeArgs(lpCmdLine);

	// Opened like any other app, or a screensaver file that is opened in Explorer.
	if (command.empty() || HasArg(lpCmdLine, { L"/pool", L"/POOL", L"/c", L"/C" })) {
		ShowSettingsWindow(hInstance);
		return 0;
	}

	PickRandomModes();
	RegisterScreenWindowClass(hInstance);

	if (HasArg(lpCmdLine, { L"/p", L"/P" })) return RunPreview(lpCmdLine);

	// Prevent Task Scheduler idle re-triggers from stacking a second fullscreen instance.
	HANDLE instanceMutex = CreateMutexW(NULL, FALSE, L"Local\\DualSaverInstanceMutex");
	if (instanceMutex && GetLastError() == ERROR_ALREADY_EXISTS) {
		CloseHandle(instanceMutex);
		return 0;
	}

	CreateMonitorWindows(force4K);
	const int exitCode = RunFrameLoop();
	if (instanceMutex) CloseHandle(instanceMutex);
	// Windows does this itself only for the screensaver it starts.
	if (onIdle && activation::Read().lock) LockWorkStation();
	return exitCode;
}
