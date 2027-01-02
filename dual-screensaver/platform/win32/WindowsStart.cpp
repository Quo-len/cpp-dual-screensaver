#include "WindowsStart.h"
#include "PortableSettings.h"
#include <windows.h>
#include <comdef.h>
#include <taskschd.h>
#include <tlhelp32.h>
#include <algorithm>
#include <cwchar>
#include <cwctype>
#include <filesystem>
#include <optional>
#include <system_error>
#pragma comment(lib, "taskschd.lib")

namespace fs = std::filesystem;

namespace activation {
namespace {

const wchar_t* const APP_KEY = L"Software\\DualSaver";
const wchar_t* const DESKTOP_KEY = L"Control Panel\\Desktop";
const wchar_t* const SAVER_VALUE = L"SCRNSAVE.EXE";
const wchar_t* const MINUTES_VALUE = L"StartMinutes";
// The screensaver that was selected before; empty when there was none.
const wchar_t* const PREVIOUS_VALUE = L"PreviousSaver";
const wchar_t* const PREVIOUS_SECONDS_VALUE = L"PreviousSaverSeconds";
// Set while DualSaver has left no screensaver selected, because the task starts it.
const wchar_t* const UNSELECTED_VALUE = L"UnselectedForTask";
const wchar_t* const TASK_NAME = L"DualSaver";

std::optional<std::wstring> ReadText(const wchar_t* key, const wchar_t* name)
{
	DWORD size = 0;
	if (RegGetValueW(HKEY_CURRENT_USER, key, name, RRF_RT_REG_SZ, nullptr, nullptr, &size) != ERROR_SUCCESS) return std::nullopt;
	std::wstring text(size / sizeof(wchar_t), L'\0');
	if (RegGetValueW(HKEY_CURRENT_USER, key, name, RRF_RT_REG_SZ, nullptr, text.data(), &size) != ERROR_SUCCESS) return std::nullopt;
	text.resize(wcslen(text.c_str()));
	return text;
}

std::optional<DWORD> ReadNumber(const wchar_t* name)
{
	DWORD value = 0;
	DWORD size = sizeof(value);
	if (RegGetValueW(HKEY_CURRENT_USER, APP_KEY, name, RRF_RT_REG_DWORD, nullptr, &value, &size) != ERROR_SUCCESS) return std::nullopt;
	return value;
}

bool WriteText(const wchar_t* key, const wchar_t* name, const std::wstring& text)
{
	return RegSetKeyValueW(HKEY_CURRENT_USER, key, name, REG_SZ, text.c_str(),
		static_cast<DWORD>((text.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
}

void WriteNumber(const wchar_t* name, DWORD value)
{
	RegSetKeyValueW(HKEY_CURRENT_USER, APP_KEY, name, REG_DWORD, &value, sizeof(value));
}

// Names of this program so far. Windows may store the path of a screensaver in the short 8.3 form.
bool IsOurs(const fs::path& file)
{
	std::wstring name = file.filename().wstring();
	std::transform(name.begin(), name.end(), name.begin(), [](wchar_t c) { return static_cast<wchar_t>(towlower(c)); });
	return name.starts_with(L"dualsaver.") || name.starts_with(L"dualscreensaver.") || name.starts_with(L"dualsa~") ||
	       name.starts_with(L"dualsc~");
}

fs::path ThisProgram()
{
	wchar_t path[MAX_PATH * 4] = {};
	GetModuleFileNameW(nullptr, path, static_cast<DWORD>(std::size(path)));
	return path;
}

// The program with the extension `type`, or this one when there is none.
fs::path Program(const wchar_t* type)
{
	std::error_code ec;
	for (const wchar_t* name : { L"DualSaver", L"DualScreenSaver" }) {
		const fs::path file = fs::path(ProgramFolder()) / (std::wstring(name) + type);
		if (fs::exists(file, ec)) return file;
	}
	return ThisProgram();
}

// ---------------------------------------------------------------------------
// The scheduled task
// ---------------------------------------------------------------------------

class ComScope {
public:
	ComScope() : ready(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) {}
	~ComScope() { if (ready) CoUninitialize(); }
	ComScope(const ComScope&) = delete;
	ComScope& operator=(const ComScope&) = delete;

private:
	bool ready;
};

_COM_SMARTPTR_TYPEDEF(ITaskService, __uuidof(ITaskService));
_COM_SMARTPTR_TYPEDEF(ITaskFolder, __uuidof(ITaskFolder));
_COM_SMARTPTR_TYPEDEF(IRegisteredTask, __uuidof(IRegisteredTask));

ITaskFolderPtr OpenTasks()
{
	ITaskServicePtr service;
	ITaskFolderPtr folder;
	if (FAILED(service.CreateInstance(__uuidof(TaskScheduler), nullptr, CLSCTX_INPROC_SERVER))) return folder;
	const _variant_t none;
	if (SUCCEEDED(service->Connect(none, none, none, none))) service->GetFolder(_bstr_t(L"\\"), &folder);
	return folder;
}

std::wstring Between(const std::wstring& text, const std::wstring& open, const std::wstring& close)
{
	const size_t from = text.find(open);
	if (from == std::wstring::npos) return {};
	const size_t to = text.find(close, from + open.size());
	return to == std::wstring::npos ? std::wstring() : text.substr(from + open.size(), to - from - open.size());
}

// Task Scheduler turns PT90M into PT1H30M.
int MinutesOf(const std::wstring& duration)
{
	int minutes = 0;
	int amount = 0;
	for (wchar_t c : duration) {
		if (c >= L'0' && c <= L'9') {
			amount = amount * 10 + (c - L'0');
			continue;
		}
		if (c == L'H') minutes += amount * 60;
		if (c == L'M') minutes += amount;
		amount = 0;
	}
	return minutes;
}

struct FoundTask {
	bool enabled = false;
	int minutes = 0; // 0 when it has none
};

// The task when it starts DualSaver; one that somebody made for something else is none of ours.
std::optional<FoundTask> FindTask(ITaskFolder& folder)
{
	IRegisteredTaskPtr task;
	if (FAILED(folder.GetTask(_bstr_t(TASK_NAME), &task))) return std::nullopt;
	BSTR text = nullptr;
	VARIANT_BOOL enabled = VARIANT_FALSE;
	if (FAILED(task->get_Xml(&text))) return std::nullopt;
	const _bstr_t owned(text, false);
	task->get_Enabled(&enabled);
	const std::wstring xml = static_cast<const wchar_t*>(owned);
	std::wstring command = Between(xml, L"<Command>", L"</Command>");
	std::erase(command, L'"');
	if (!IsOurs(command)) return std::nullopt;

	FoundTask found = { enabled != VARIANT_FALSE, 0 };
	found.minutes = MinutesOf(Between(xml, L"<Duration>", L"</Duration>"));
	return found;
}

std::wstring EscapeXml(const std::wstring& text)
{
	std::wstring out;
	for (wchar_t c : text) {
		if (c == L'&') out += L"&amp;";
		else if (c == L'<') out += L"&lt;";
		else if (c == L'>') out += L"&gt;";
		else out += c;
	}
	return out;
}

// Without `replace` this fails when somebody else has a task of this name.
bool CreateTask(ITaskFolder& folder, int minutes, bool replace)
{
	// A task is stopped after three days and runs at low priority unless told otherwise.
	const std::wstring xml = LR"(<?xml version="1.0" encoding="UTF-16"?>
<Task version="1.3" xmlns="http://schemas.microsoft.com/windows/2004/02/mit/task">
  <RegistrationInfo><Description>Shows DualSaver over the open windows when the PC is idle. Change it in DualSaver, under When to start.</Description></RegistrationInfo>
  <Triggers><IdleTrigger><Enabled>true</Enabled></IdleTrigger></Triggers>
  <Settings>
    <MultipleInstancesPolicy>IgnoreNew</MultipleInstancesPolicy>
    <DisallowStartIfOnBatteries>false</DisallowStartIfOnBatteries>
    <StopIfGoingOnBatteries>false</StopIfGoingOnBatteries>
    <IdleSettings><Duration>PT)" + std::to_wstring(minutes) + LR"(M</Duration><WaitTimeout>PT1H</WaitTimeout><StopOnIdleEnd>false</StopOnIdleEnd><RestartOnIdle>false</RestartOnIdle></IdleSettings>
    <ExecutionTimeLimit>PT0S</ExecutionTimeLimit>
    <Priority>5</Priority>
  </Settings>
  <Actions><Exec><Command>)" + EscapeXml(Program(L".exe").wstring()) + LR"(</Command><Arguments>/idle</Arguments></Exec></Actions>
</Task>)";
	IRegisteredTaskPtr task;
	const _variant_t none;
	return SUCCEEDED(folder.RegisterTask(_bstr_t(TASK_NAME), _bstr_t(xml.c_str()), replace ? TASK_CREATE_OR_UPDATE : TASK_CREATE, none, none,
		TASK_LOGON_INTERACTIVE_TOKEN, none, &task));
}

// ---------------------------------------------------------------------------
// The selected screensaver
// ---------------------------------------------------------------------------

int SelectedSeconds()
{
	int seconds = 0;
	SystemParametersInfoW(SPI_GETSCREENSAVETIMEOUT, 0, &seconds, 0);
	return seconds;
}

void SetSeconds(int seconds)
{
	SystemParametersInfoW(SPI_SETSCREENSAVETIMEOUT, static_cast<UINT>(seconds), nullptr, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
}

void SelectNone()
{
	RegDeleteKeyValueW(HKEY_CURRENT_USER, DESKTOP_KEY, SAVER_VALUE);
}

bool SelectSaver(const std::wstring& file)
{
	if (!WriteText(DESKTOP_KEY, SAVER_VALUE, file)) return false;
	return SystemParametersInfoW(SPI_SETSCREENSAVEACTIVE, TRUE, nullptr, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE) != FALSE;
}

// Windows itself selects a screensaver by its short path, because of spaces.
std::wstring SaverPath()
{
	const std::wstring file = Program(L".scr").wstring();
	wchar_t path[MAX_PATH * 4] = {};
	const DWORD length = GetShortPathNameW(file.c_str(), path, static_cast<DWORD>(std::size(path)));
	return length > 0 && length < std::size(path) ? path : file;
}

void RememberSelected(const std::wstring& selected)
{
	if (IsOurs(selected)) return;
	// Without this an unselected DualSaver would look like "there was none" on the second call.
	if (selected.empty() && ReadText(APP_KEY, PREVIOUS_VALUE)) return;
	WriteText(APP_KEY, PREVIOUS_VALUE, selected);
	WriteNumber(PREVIOUS_SECONDS_VALUE, static_cast<DWORD>(SelectedSeconds()));
}

// None being selected is the user's own choice and stays, unless the task was the reason.
void RestoreSelected(const std::wstring& selected)
{
	const std::optional<std::wstring> previous = ReadText(APP_KEY, PREVIOUS_VALUE);
	std::error_code ec;
	if (IsOurs(selected) || (selected.empty() && ReadNumber(UNSELECTED_VALUE))) {
		if (previous && !previous->empty() && fs::exists(*previous, ec)) {
			SelectSaver(*previous);
			if (const auto seconds = ReadNumber(PREVIOUS_SECONDS_VALUE)) SetSeconds(static_cast<int>(*seconds));
		} else {
			SelectNone();
		}
	}
	RegDeleteKeyValueW(HKEY_CURRENT_USER, APP_KEY, PREVIOUS_VALUE);
	RegDeleteKeyValueW(HKEY_CURRENT_USER, APP_KEY, PREVIOUS_SECONDS_VALUE);
	RegDeleteKeyValueW(HKEY_CURRENT_USER, APP_KEY, UNSELECTED_VALUE);
}

bool HasSettingsWindow(DWORD process)
{
	for (HWND hwnd = nullptr; (hwnd = FindWindowExW(nullptr, hwnd, L"DualSaverSettingsClass", nullptr)) != nullptr;) {
		DWORD owner = 0;
		GetWindowThreadProcessId(hwnd, &owner);
		if (owner == process) return true;
	}
	return false;
}

} // namespace

std::wstring ProgramFolder()
{
	std::error_code ec;
	if (const auto folder = ReadText(APP_KEY, L"InstallFolder"); folder && fs::exists(fs::path(*folder) / L"DualSaver.exe", ec)) return *folder;
	return ThisProgram().parent_path().wstring();
}

Choice Read()
{
	const ComScope com;
	Choice choice;
	BOOL lock = FALSE;
	SystemParametersInfoW(SPI_GETSCREENSAVESECURE, 0, &lock, 0);
	choice.lock = lock != FALSE;

	int minutes = static_cast<int>(ReadNumber(MINUTES_VALUE).value_or(0));
	std::optional<FoundTask> task;
	if (const ITaskFolderPtr folder = OpenTasks()) task = FindTask(*folder);
	if (task && task->enabled) {
		choice.mode = StartMode::Task;
		if (minutes == 0) minutes = task->minutes;
	} else if (IsOurs(ReadText(DESKTOP_KEY, SAVER_VALUE).value_or(L""))) {
		BOOL active = FALSE;
		SystemParametersInfoW(SPI_GETSCREENSAVEACTIVE, 0, &active, 0);
		if (active) {
			choice.mode = StartMode::Screensaver;
			minutes = (SelectedSeconds() + 30) / 60;
		}
	}
	if (minutes != 0) choice.minutes = std::clamp(minutes, LEAST_MINUTES, MOST_MINUTES);
	return choice;
}

bool Apply(const Choice& choice)
{
	if (PortableSettingsFile()) return false;
	const ComScope com;
	const ITaskFolderPtr folder = OpenTasks();
	const bool hasTask = folder && FindTask(*folder);
	const std::wstring selected = ReadText(DESKTOP_KEY, SAVER_VALUE).value_or(L"");
	WriteNumber(MINUTES_VALUE, static_cast<DWORD>(choice.minutes));

	if (choice.mode == StartMode::Task) {
		if (!folder || !CreateTask(*folder, choice.minutes, hasTask)) return false;
		RememberSelected(selected);
		SelectNone();
		WriteNumber(UNSELECTED_VALUE, 1);
	} else {
		if (hasTask && FAILED(folder->DeleteTask(_bstr_t(TASK_NAME), 0))) return false;
		if (choice.mode == StartMode::Off) {
			RestoreSelected(selected);
			return true;
		}
		RememberSelected(selected);
		if (!SelectSaver(SaverPath())) return false;
		RegDeleteKeyValueW(HKEY_CURRENT_USER, APP_KEY, UNSELECTED_VALUE);
		SetSeconds(choice.minutes * 60);
	}
	SystemParametersInfoW(SPI_SETSCREENSAVESECURE, choice.lock ? TRUE : FALSE, nullptr, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE);
	return true;
}

void CloseRunning(bool settingsToo)
{
	const fs::path folder = ThisProgram().parent_path();
	HANDLE list = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
	if (list == INVALID_HANDLE_VALUE) return;
	PROCESSENTRY32W entry = { sizeof(entry) };
	for (BOOL more = Process32FirstW(list, &entry); more; more = Process32NextW(list, &entry)) {
		if (entry.th32ProcessID == GetCurrentProcessId() || !IsOurs(entry.szExeFile)) continue;
		if (!settingsToo && HasSettingsWindow(entry.th32ProcessID)) continue;
		HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_TERMINATE | SYNCHRONIZE, FALSE, entry.th32ProcessID);
		if (!process) continue;
		wchar_t path[MAX_PATH * 4] = {};
		DWORD size = static_cast<DWORD>(std::size(path));
		std::error_code ec;
		// A saver keeps nothing that could be lost.
		if (QueryFullProcessImageNameW(process, 0, path, &size) && fs::equivalent(fs::path(path).parent_path(), folder, ec)) {
			TerminateProcess(process, 0);
			WaitForSingleObject(process, 3000);
		}
		CloseHandle(process);
	}
	CloseHandle(list);
}

} // namespace activation
