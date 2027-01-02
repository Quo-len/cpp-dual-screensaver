#include "ConfigState.h"
#include "PortableSettings.h"
#include <algorithm>

namespace config {

namespace {

struct StartOption {
    activation::StartMode mode;
    const wchar_t* name;
    const wchar_t* description;
};

const StartOption kOptions[] = {
    { activation::StartMode::Screensaver, L"Windows screensaver",
      L"Windows starts DualSaver like any other screensaver, exactly after the chosen time. Transparent savers such as "
      L"Blood or Snowfall show on black, because Windows runs screensavers on an empty desktop." },
    { activation::StartMode::Task, L"Scheduled task, over my windows",
      L"Windows Task Scheduler starts DualSaver when the PC is idle, and transparent savers show over your open windows. "
      L"Nothing runs in the background while you work. Windows needs a few minutes to notice that the PC is idle, so a "
      L"very short time can start later. It does not start during videos, games and presentations." },
    { activation::StartMode::Off, L"Off", L"DualSaver starts only when you open it. The screensaver you had before is selected again." },
};

const wchar_t* const kPortableNote =
    L"This is the portable version. It starts only when you open it, so that deleting its folder leaves nothing behind in "
    L"Windows. To start it after some minutes without mouse or keyboard, use DualSaver-Setup.exe.";

int PaintChoices(ConfigState& st, HDC dc, int x0, int y, int contentW, const RECT& viewport) {
    const Theme& t = st.theme;
    const int textX = x0 + st.S(52);
    const int textW = contentW - st.S(70);
    for (const StartOption& option : kOptions) {
        const int index = static_cast<int>(option.mode);
        const bool chosen = st.start.mode == option.mode;
        const int textH = MeasureWrapped(dc, option.description, textW, st.fonts.note);
        const RECT card = { x0, y, x0 + contentW, y + textH + st.S(50) };
        const bool hover = IsHover(st, HitKind::StartMode, index);
        FillRound(st, card, 8.0f * st.scale, hover ? t.hover : t.card);
        StrokeRound(st, card, 8.0f * st.scale, chosen ? t.accent : t.border);

        const RECT ring = { x0 + st.S(18), y + st.S(14), x0 + st.S(38), y + st.S(34) };
        StrokeRound(st, ring, 10.0f * st.scale, chosen ? t.accent : t.subtle, (std::max)(1.0f, 1.5f * st.scale));
        if (chosen) {
            FillRound(st, { ring.left + st.S(5), ring.top + st.S(5), ring.right - st.S(5), ring.bottom - st.S(5) }, 5.0f * st.scale, t.accent);
        }
        DrawTextIn(st, dc, option.name, { textX, y + st.S(12), card.right - st.S(18), y + st.S(36) }, st.fonts.bodySemi, t.text,
            DT_SINGLELINE | DT_VCENTER);
        DrawTextIn(st, dc, option.description, { textX, y + st.S(38), textX + textW, y + st.S(38) + textH }, st.fonts.note, t.muted, DT_WORDBREAK);
        AddHit(st, card, HitKind::StartMode, index, viewport);
        y = card.bottom + st.S(10);
    }

    if (st.start.mode == activation::StartMode::Off) return y;
    return PaintSettingsCard(st, dc, st.startItems, x0, y + st.S(10), contentW, viewport) + st.S(10);
}

} // namespace

void LoadStartChoice(ConfigState& st) {
    st.start = st.savedStart = activation::Read();
    st.startItems = {
        { L"", L"Start after (minutes):", SettingType::Int, &st.start.minutes, 5, activation::LEAST_MINUTES, activation::MOST_MINUTES, 0,
          L"Time without mouse or keyboard." },
        { L"", L"Ask for sign-in afterwards:", SettingType::Bool, &st.start.lock, 0, 0, 1, 0,
          L"Locks the PC when the saver ends." },
    };
}

void PaintStartRow(ConfigState& st, HDC dc) {
    const Theme& t = st.theme;
    const RECT row = { st.S(8), st.S(kStartRowTop), st.S(kSidebarW) - st.S(10), st.S(kStartRowTop + kRowH) };
    const bool isSelected = st.selected == kStartPage;
    if (isSelected || IsHover(st, HitKind::StartPage)) FillRound(st, row, 5.0f * st.scale, isSelected ? t.selected : t.hover);
    if (isSelected) {
        const int middle = (row.top + row.bottom) / 2;
        FillRound(st, { row.left, middle - st.S(8), row.left + st.S(3), middle + st.S(8) }, 1.5f * st.scale, t.accent);
    }
    DrawTextIn(st, dc, L"When to start", { st.S(20), row.top, row.right - st.S(8), row.bottom },
        isSelected ? st.fonts.bodySemi : st.fonts.body, t.text, DT_SINGLELINE | DT_VCENTER);
    AddHit(st, row, HitKind::StartPage, -1, row);
}

int PaintStartPage(ConfigState& st, HDC dc, int x0, int y, int contentW, const RECT& viewport) {
    const Theme& t = st.theme;
    DrawTextIn(st, dc, L"When to start", { x0, y, x0 + contentW, y + st.S(38) }, st.fonts.title, t.text, DT_SINGLELINE | DT_VCENTER);
    y += st.S(56);

    if (PortableSettingsFile()) {
        const int noteH = MeasureWrapped(dc, kPortableNote, contentW, st.fonts.body);
        DrawTextIn(st, dc, kPortableNote, { x0, y, x0 + contentW, y + noteH }, st.fonts.body, t.muted, DT_WORDBREAK);
        y += noteH + st.S(10);
    } else {
        y = PaintChoices(st, dc, x0, y, contentW, viewport);
    }

    const RECT now = { x0, y + st.S(10), x0 + st.S(180), y + st.S(46) };
    DrawButton(st, dc, now, L"Save and start now", false, IsHover(st, HitKind::StartNow), true);
    AddHit(st, now, HitKind::StartNow, -1, viewport);
    return now.bottom;
}

} // namespace config
