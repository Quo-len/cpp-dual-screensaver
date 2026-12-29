// Browser backend of Assets.h. The renderer sources are embedded like on Linux and macOS;
// bad_apple.bin is large, so the page downloads it only when that saver is opened.
#include "Assets.h"
#include "AssetsEmbedded.h"
#include <emscripten/emscripten.h>

static AssetView g_badApple;

// `data` must stay allocated: the page never frees it.
extern "C" EMSCRIPTEN_KEEPALIVE void ds_load_bad_apple(const uint8_t* data, size_t size) {
    g_badApple = { data, size };
}

AssetView BadAppleAsset() {
    return g_badApple;
}

AssetView RendererSourceAsset(int index) {
    if (index < 0 || index >= kRendererSourceCount) return {};
    const uint8_t* begin = kRendererSources[index].begin;
    return { begin, static_cast<size_t>(kRendererSources[index].end - begin) };
}

std::filesystem::path ExecutableDir() {
    return "/";
}
