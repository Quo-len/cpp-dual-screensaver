// Browser host: the functions web/*.js calls. It runs one saver at a time, drawing into a pixel
// buffer that player.js uploads to the canvas after every ds_frame().
#include "ScreensaverRegistry.h"
#include "ScreenData.h"
#include "SettingsModel.h"
#include "DesktopWeb.h"
#include "settings/ClockSettings.h"
#include "Clock.h"
#include "PixelCanvas.h"
#include "Random.h"
#include <emscripten/emscripten.h>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

struct WebScreen {
    ScreenData data;
    std::vector<uint32_t> pixels;
    int width = 0;
    int height = 0;
    const ScreensaverDef* def = nullptr;
    bool transparent = false;
    uint64_t lastFrameMs = 0;
};

WebScreen g_screen;

// What the page must know about a saver beyond its registration.
struct WebExtra {
    const char* code;
    const char* asset;  // file to pass to ds_load_bad_apple before starting it
    const char* note;
};

constexpr WebExtra kWebExtras[] = {
    { "badapple", "bad_apple.bin", nullptr },
    { "monitor", nullptr, "Browsers cannot read system load, so these figures are simulated." },
};

void AppendUtf8(std::string& out, uint32_t c) {
    if (c < 0x80) {
        out += static_cast<char>(c);
    } else if (c < 0x800) {
        out += static_cast<char>(0xC0 | (c >> 6));
        out += static_cast<char>(0x80 | (c & 0x3F));
    } else if (c < 0x10000) {
        out += static_cast<char>(0xE0 | (c >> 12));
        out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (c & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (c >> 18));
        out += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (c & 0x3F));
    }
}

template <typename Char>
std::string JsonString(const Char* text) {
    std::string out = "\"";
    for (; text && *text; ++text) {
        const uint32_t c = static_cast<uint32_t>(*text);
        if (c == '"' || c == '\\') out += '\\';
        if (c < 0x20) out += ' ';
        else AppendUtf8(out, c);
    }
    return out + '"';
}

std::string JsonNumber(double v) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.7g", v);
    return buf;
}

std::string SettingJson(const SettingItem& item) {
    static constexpr const char* TYPES[] = { "int", "float", "bool" };
    std::string out = "{\"key\":" + JsonString(item.key) + ",\"label\":" + JsonString(config::DisplayLabel(item).c_str()) +
        ",\"type\":\"" + TYPES[static_cast<int>(item.type)] + "\",\"default\":" + JsonNumber(item.defVal) +
        ",\"min\":" + JsonNumber(item.minVal) + ",\"max\":" + JsonNumber(item.maxVal) +
        ",\"step\":" + JsonNumber(config::StepOf(item)) + ",\"precision\":" + std::to_string(item.precision) +
        ",\"description\":" + JsonString(item.description) + ",\"choices\":[";
    for (int i = 0; item.choiceNames && i < item.choiceCount; ++i) {
        if (i) out += ',';
        out += JsonString(item.choiceNames[i]);
    }
    return out + "]}";
}

std::string SaverJson(const ScreensaverDef& def) {
    const config::SaverInfo* info = config::FindSaverInfo(def);
    std::string out = "{\"id\":" + std::to_string(def.id) + ",\"code\":" + JsonString(def.codeName) +
        ",\"name\":" + JsonString(def.name) + ",\"category\":" + std::to_string(config::CategoryOf(def)) +
        ",\"description\":" + JsonString(info ? info->description : L"");
    for (const WebExtra& extra : kWebExtras) {
        if (std::strcmp(extra.code, def.codeName) != 0) continue;
        if (extra.asset) out += ",\"asset\":" + JsonString(extra.asset);
        if (extra.note) out += ",\"note\":" + JsonString(extra.note);
    }
    out += ",\"aliases\":[";
    for (size_t i = 0; i < def.aliases.size(); ++i) {
        if (i) out += ',';
        out += JsonString(def.aliases[i].c_str());
    }
    out += "],\"settings\":[";
    for (size_t i = 0; i < def.settings.size(); ++i) {
        if (i) out += ',';
        out += SettingJson(def.settings[i]);
    }
    return out + "]}";
}

} // namespace

extern "C" {

// Every saver with its category, description and settings, as JSON.
EMSCRIPTEN_KEEPALIVE const char* ds_catalog() {
    static std::string json;
    json = "{\"categories\":[";
    for (int i = 0; i < config::CatCount; ++i) {
        if (i) json += ',';
        json += JsonString(config::kCategoryNames[i]);
    }
    json += "],\"savers\":[";
    bool first = true;
    for (const ScreensaverDef& def : ScreensaverRegistry::GetAll()) {
        if (!first) json += ',';
        first = false;
        json += SaverJson(def);
    }
    json += "]}";
    return json.c_str();
}

// Returns 1 when the running saver must be started again for the change to show.
EMSCRIPTEN_KEEPALIVE int ds_set(const char* key, double value) {
    const std::wstring wide(key, key + std::strlen(key));  // setting keys are ASCII
    for (const ScreensaverDef& def : ScreensaverRegistry::GetAll()) {
        for (const SettingItem& item : def.settings) {
            if (wide != item.key) continue;
            config::SetValue(item, value);
            return item.valPtr == &g_TextSize || item.valPtr == def.transparentOption;
        }
    }
    return 0;
}

EMSCRIPTEN_KEEPALIVE void ds_stop() {
    g_screen = WebScreen{};
}

EMSCRIPTEN_KEEPALIVE void ds_resize(int width, int height) {
    if (width <= 0 || height <= 0) return;
    g_screen.width = width;
    g_screen.height = height;
    g_screen.pixels.assign(static_cast<size_t>(width) * height, g_screen.transparent ? 0x00000000 : 0xFF000000);
    g_screen.data.fullRedraw = true;
    if (g_screen.transparent) ApplyDesktop(g_screen.data, width, height);
}

EMSCRIPTEN_KEEPALIVE int ds_start(int id, int width, int height, uint32_t seed) {
    ds_stop();
    const ScreensaverDef* def = ScreensaverRegistry::GetById(id);
    if (!def || width <= 0 || height <= 0) return 0;
    SeedRand(seed);
    g_screen.def = def;
    g_screen.transparent = def->IsTransparent();
    g_screen.data.isPrimary = true;
    g_screen.data.startTime = NowMs();
    g_screen.data.termFont = TerminalFont(g_TextSize);
    ds_resize(width, height);
    return 1;
}

// Freezes the savers' clock at `ms`, for tests/web_smoke.mjs.
EMSCRIPTEN_KEEPALIVE void ds_test_clock(double ms) {
    SetTestClock(true, static_cast<uint64_t>(ms));
}

// Whether a saver, with its current settings, draws premultiplied see-through pixels.
EMSCRIPTEN_KEEPALIVE int ds_transparent(int id) {
    const ScreensaverDef* def = ScreensaverRegistry::GetById(id);
    return def && def->IsTransparent();
}

// Draws the next frame and returns its 0xAARRGGBB pixels, or null when nothing changed.
EMSCRIPTEN_KEEPALIVE const uint32_t* ds_frame() {
    WebScreen& s = g_screen;
    if (!s.def) return nullptr;
    const Frame frame{ s.pixels.data(), s.width, s.height, s.width };
    if (!s.def->skipsClear) ClearFrame(frame, frame.Bounds());

    RenderContext ctx;
    ctx.data = &s.data;
    ctx.width = s.width;
    ctx.height = s.height;
    ctx.frame = frame;
    const FontMetrics fm = MeasureFont(s.data.termFont);
    ctx.SetCell(fm.charWidth, fm.height);
    const uint64_t now = NowMs();
    ctx.deltaTime = s.lastFrameMs ? FrameDelta(static_cast<double>(now - s.lastFrameMs) / 1000.0) : 0.033f;
    s.lastFrameMs = now;
    ctx.totalTime = static_cast<double>(now - s.data.startTime) / 1000.0;
    ctx.frameIndex = s.data.frameCounter;

    s.data.BeginFrameDamage();
    ScreensaverRegistry::Execute(s.def->id, ctx);
    if (s.transparent) ScreensaverRegistry::KeyOptionalTransparency(s.def, frame, s.data);
    if (s.data.canCopyDesktop) ServeDesktopCopies(s.data);
    s.data.frameCounter++;
    const bool changed = s.data.dirtyAll || s.data.fullRedraw || !s.data.dirtyRects.empty();
    s.data.fullRedraw = false;
    return changed ? s.pixels.data() : nullptr;
}

} // extern "C"
