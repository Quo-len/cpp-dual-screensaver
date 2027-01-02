// The page about when to start, and what its buttons do. Linux and macOS let the user, not an app, choose
// the screensaver, so it can only help with that.
#include "ConfigScreenState.h"
#include "Settings.h"
#include <filesystem>
#include <fstream>
#include <iterator>
#include <system_error>
#ifdef __linux__
#include "XScreenSaverFile.h"
#endif

namespace config::sdl {

namespace {

namespace fs = std::filesystem;

#if defined(__linux__) || defined(__APPLE__)
fs::path Home() {
    const char* home = SDL_getenv("HOME");
    return home ? home : "";
}
#endif

#ifdef __linux__

const wchar_t* const kText =
    L"XScreenSaver can start DualSaver when nobody uses the PC: add it here, then pick DualSaver in XScreenSaver's "
    L"settings. On Wayland start the command \"dualsaver\" from your idle tool, such as swayidle or hypridle.";

fs::path ListFile() { return Home() / ".xscreensaver"; }

std::string ReadList() {
    std::ifstream in(ListFile(), std::ios::binary);
    return { std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
}

// Written next to the file first, so that a full disk cannot destroy the user's settings.
bool WriteList(const std::string& text) {
    std::error_code ec;
    const fs::path file = fs::canonical(ListFile(), ec);
    if (ec) return false;
    fs::path next = file;
    next += ".dualsaver";
    {
        std::ofstream out(next, std::ios::binary | std::ios::trunc);
        out << text;
        out.close();
        if (!out) {
            fs::remove(next, ec);
            return false;
        }
    }
    fs::permissions(next, fs::status(file, ec).permissions(), ec);
    fs::rename(next, file, ec);
    return !ec;
}

#elif defined(__APPLE__)

const wchar_t* const kText =
    L"macOS starts the screen saver that you pick in System Settings, under Screen Saver. Savers shown there cannot be "
    L"see-through; with Start now they show over your open windows.";

// The Finder asks for a password where one is needed, and the files can be put back from the Trash.
bool MoveToTrash(const fs::path& path) {
    const std::string script = "on run argv\ntell application \"Finder\" to delete (POSIX file (item 1 of argv) as alias)\nend run";
    const std::string file = path.string();
    const char* const args[] = { "/usr/bin/osascript", "-e", script.c_str(), file.c_str(), nullptr };
    SDL_Process* process = SDL_CreateProcess(args, false);
    if (!process) return false;
    int code = 1;
    SDL_WaitProcess(process, true, &code);
    SDL_DestroyProcess(process);
    return code == 0;
}

// The app's folder DualSaver.app, or nothing when it runs from somewhere else.
fs::path AppBundle() {
    const char* base = SDL_GetBasePath(); // .../DualSaver.app/Contents/Resources/
    for (fs::path p = base ? base : ""; p.has_relative_path(); p = p.parent_path()) {
        if (p.extension() == ".app") return p;
    }
    return {};
}

void Uninstall(State& st) {
    const SDL_MessageBoxButtonData buttons[] = {
        { SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT | SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Cancel" },
        { 0, 1, "Move to Trash" },
    };
    const SDL_MessageBoxData data = {
        SDL_MESSAGEBOX_WARNING, st.window, "DualSaver", "Move DualSaver and its screen saver to the Trash? Your settings stay.",
        static_cast<int>(SDL_arraysize(buttons)), buttons, nullptr,
    };
    int answer = 0;
    if (!SDL_ShowMessageBox(&data, &answer) || answer != 1) return;
    bool ok = true;
    std::error_code ec;
    for (const fs::path& path : { Home() / "Library/Screen Savers/DualSaver.saver", fs::path("/Library/Screen Savers/DualSaver.saver"), AppBundle() }) {
        if (!path.empty() && fs::exists(path, ec)) ok = MoveToTrash(path) && ok;
    }
    if (ok) st.running = false;
    else SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "DualSaver", "Not everything could be moved to the Trash.", st.window);
}

#else

const wchar_t* const kText = L"Shows the screensaver now.";

#endif

} // namespace

void PaintStartRow(State& st) {
    const Theme& t = st.theme;
    const Rect row = { st.S(8), st.S(kStartRowTop), st.S(kSidebarW) - st.S(10), st.S(kStartRowTop + kRowH) };
    const bool isSelected = st.selected == kStartPage;
    if (isSelected || IsHover(st, HitKind::StartPage)) st.painter.FillRound(row, 5.0f * st.scale, isSelected ? t.selected : t.hover);
    if (isSelected) {
        const int mid = (row.y0 + row.y1) / 2;
        st.painter.FillRound({ row.x0, mid - st.S(8), row.x0 + st.S(3), mid + st.S(8) }, 1.5f * st.scale, t.accent);
    }
    (isSelected ? st.fonts.bodySemi : st.fonts.body).Draw(st.painter, L"When to start",
        { st.S(20), row.y0, row.x1 - st.S(8), row.y1 }, t.text, ui::kVCenter);
    AddHit(st, row, HitKind::StartPage, -1, row);
}

int PaintStartPage(State& st, int x0, int y, int contentW, const Rect& viewport) {
    const Theme& t = st.theme;
    st.fonts.title.Draw(st.painter, L"When to start", { x0, y, x0 + contentW, y + st.S(38) }, t.text, ui::kVCenter);
    y += st.S(56);
    const int textH = st.fonts.body.WrappedHeight(kText, contentW);
    st.fonts.body.Draw(st.painter, kText, { x0, y, x0 + contentW, y + textH }, t.muted, ui::kWrap);
    y += textH + st.S(20);

    const auto button = [&](HitKind kind, const wchar_t* label) {
        const Rect b = { x0, y, x0 + st.S(260), y + st.S(36) };
        DrawButton(st, b, label, false, IsHover(st, kind), true);
        AddHit(st, b, kind, -1, viewport);
        y = b.y1 + st.S(10);
    };
    button(HitKind::StartNow, L"Save and start now");
#ifdef __linux__
    std::string list = ReadList();
    if (xscreensaver::IsListed(list)) button(HitKind::ToggleXScreenSaver, L"Remove from XScreenSaver");
    else if (xscreensaver::AddModule(list)) button(HitKind::ToggleXScreenSaver, L"Add to XScreenSaver");
#elif defined(__APPLE__)
    button(HitKind::SystemSettings, L"Open Screen Saver settings");
    button(HitKind::Uninstall, L"Uninstall DualSaver...");
#endif
    return y;
}

void RunStartAction(State& st, HitKind kind) {
    switch (kind) {
    case HitKind::StartNow:
        SaveSettings();
        st.startSaver = true;
        st.running = false;
        break;
#ifdef __linux__
    case HitKind::ToggleXScreenSaver: {
        std::string list = ReadList();
        if (xscreensaver::IsListed(list)) xscreensaver::RemoveModule(list);
        else if (!xscreensaver::AddModule(list)) break;
        if (!WriteList(list)) {
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "DualSaver", "Could not write ~/.xscreensaver.", st.window);
        }
        break;
    }
#elif defined(__APPLE__)
    case HitKind::SystemSettings:
        SDL_OpenURL("x-apple.systempreferences:com.apple.ScreenSaver-Settings.extension");
        break;
    case HitKind::Uninstall:
        Uninstall(st);
        break;
#endif
    default:
        break;
    }
}

} // namespace config::sdl
