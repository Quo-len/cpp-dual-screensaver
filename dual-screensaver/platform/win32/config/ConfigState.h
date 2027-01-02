#pragma once
// Shared state and helpers of the Win32 settings window (ConfigUI.h is its public entry point).
#include "framework.h"
#include "WindowsStart.h"
#include "ScreensaverRegistry.h"
#include "HostScreen.h"
#include "SettingsModel.h"
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace Gdiplus { class Graphics; }

namespace config {

// Follows the Windows app light/dark mode and accent color.
struct Theme {
    bool dark = false;
    COLORREF bg, sidebar, card, hover, selected, border, text, muted, subtle, rail, accent, accentHover, onAccent;
};

// ---------------------------------------------------------------------------
// Window state
// ---------------------------------------------------------------------------

enum class HitKind {
    None, ListRow, ListCheck, PoolAll, PoolNone, PoolSwitch, AssignPrimary, AssignSecondary,
    ResetDefaults, Slider, ValueBox, BoolSwitch, Randomize, Cancel, Save, StartPage, StartMode, StartNow, StartSelected
};

struct Hit {
    RECT rc = {};
    HitKind kind = HitKind::None;
    int index = -1;
    bool operator==(const Hit& o) const { return kind == o.kind && index == o.index; }
};

struct Fonts {
    HFONT title = nullptr, section = nullptr, body = nullptr, bodySemi = nullptr, note = nullptr, caps = nullptr;
    void Destroy() {
        for (HFONT f : { title, section, body, bodySemi, note, caps }) if (f) DeleteObject(f);
        *this = Fonts();
    }
};

constexpr UINT_PTR kPreviewTimer = 1;
constexpr UINT kMsgEditDone = WM_APP + 1;

constexpr int kClientW = 1020;
constexpr int kClientH = 700;
constexpr int kSidebarW = 300;
constexpr int kFooterH = 68;
constexpr int kListTop = 122;
constexpr int kStartRowTop = 72;
constexpr int kRowH = 36;
constexpr int kCategoryH = 34;
constexpr int kPad = 32;

// `selected` while the page about when to start is shown instead of a saver.
constexpr int kStartPage = -1;

struct ConfigState {
    HWND hwnd = nullptr;
    DPI_AWARENESS_CONTEXT saverDpi = nullptr; // what a saver runs with; the settings use a sharper one
    float scale = 1.0f;
    Theme theme;
    Fonts fonts;
    HBRUSH editBrush = nullptr;

    std::vector<ListRow> rows;
    int listContentH = 0;
    int listScroll = 0;
    int selected = 0;

    int detailScroll = 0;
    int detailContentH = 0;

    std::vector<Hit> hits;
    Hit hover;
    Hit pressed;
    int dragItem = -1;
    int activeSlider = -1;
    bool trackingLeave = false;

    HWND edit = nullptr;
    int editItem = -1;
    bool closingEdit = false;

    Snapshot saved;
    activation::Choice start;
    activation::Choice savedStart;
    std::vector<SettingItem> startItems; // the values of `start` that are edited like settings

    // Back buffer for flicker-free painting
    DibSurface back;

    // Live preview of the selected screensaver
    std::unique_ptr<HostScreen> preview;
    int previewMode = -1;
    DibSurface pv;
    RECT pvRect = {};
    LARGE_INTEGER pvLast = {};

    int S(float v) const { return static_cast<int>(std::lround(v * scale)); }

    Gdiplus::Graphics* g = nullptr;
};

inline int ClientWidth(HWND hwnd) { RECT rc; GetClientRect(hwnd, &rc); return rc.right; }
inline int ClientHeight(HWND hwnd) { RECT rc; GetClientRect(hwnd, &rc); return rc.bottom; }

// Fonts, theme and layout (ConfigModel.cpp)
void CreateFonts(ConfigState& st);
void ApplyTheme(ConfigState& st);
void BuildRows(ConfigState& st);
int ListViewportH(const ConfigState& st);
int DetailViewportH(const ConfigState& st);
void ClampScroll(ConfigState& st);
bool HasUnsavedChanges(const ConfigState& st);

// Live preview (ConfigPreview.cpp)
void RestartPreview(ConfigState& st);
void RenderPreviewFrame(ConfigState& st);
void PresentPreview(ConfigState& st);

// Drawing primitives and controls; they paint through st.g (ConfigWidgets.cpp)
void FillRound(ConfigState& st, const RECT& rc, float r, COLORREF c, BYTE alpha = 255);
void StrokeRound(ConfigState& st, const RECT& rc, float r, COLORREF c, float width = 1.0f);
void FillRectSolid(HDC dc, const RECT& rc, COLORREF c);
void DrawTextIn(ConfigState& st, HDC dc, const std::wstring& s, RECT rc, HFONT font, COLORREF color, UINT format);
int MeasureWrapped(HDC dc, const std::wstring& s, int width, HFONT font);
int MeasureWidth(HDC dc, const std::wstring& s, HFONT font);
void AddHit(ConfigState& st, const RECT& rc, HitKind kind, int index, const RECT& clip);
bool IsHover(const ConfigState& st, HitKind kind, int index = -1);
void DrawSwitch(ConfigState& st, const RECT& rc, bool on, bool hover, bool enabled);
void DrawCheckbox(ConfigState& st, const RECT& rc, bool on, bool hover);
void DrawButton(ConfigState& st, HDC dc, const RECT& rc, const std::wstring& label, bool accent, bool hover, bool enabled);
void DrawSlider(ConfigState& st, const RECT& track, double fraction, bool hover, bool dragging);

// One card with a row for each setting; returns the y below it (ConfigPaint.cpp)
int PaintSettingsCard(ConfigState& st, HDC dc, const std::vector<SettingItem>& items, int x0, int y, int contentW, const RECT& viewport);

// The page about when to start and its row above the savers (ConfigStartPage.cpp)
void LoadStartChoice(ConfigState& st);
void PaintStartRow(ConfigState& st, HDC dc);
int PaintStartPage(ConfigState& st, HDC dc, int x0, int y, int contentW, const RECT& viewport);

// Paints the whole window and records clickable regions in st.hits (ConfigPaint.cpp)
void Paint(ConfigState& st, HDC target);

} // namespace config
