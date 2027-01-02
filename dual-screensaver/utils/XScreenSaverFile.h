#pragma once
#include <string>

// Edits the text of ~/.xscreensaver, where XScreenSaver lists the programs it can show. Each one is a
// line that ends in "\n\" inside the value of "programs:".
namespace xscreensaver {

inline constexpr const char* MODULE = "dualsaver --xscreensaver";

inline bool IsListed(const std::string& text) { return text.find(MODULE) != std::string::npos; }

// False when the file has no list yet; XScreenSaver writes one when its settings are saved.
inline bool AddModule(std::string& text) {
    if (IsListed(text)) return true;
    const bool first = text.starts_with("programs:");
    const size_t key = first ? 0 : text.find("\nprograms:");
    const size_t end = key == std::string::npos ? key : text.find("\\\n", key + 1);
    const size_t lineEnd = key == std::string::npos ? key : text.find('\n', key + 1);
    if (end == std::string::npos || end + 1 != lineEnd) return false;
    text.insert(lineEnd + 1, std::string("  \"DualSaver\"  ") + MODULE + "  \\n\\\n");
    return true;
}

inline void RemoveModule(std::string& text) {
    for (size_t at; (at = text.find(MODULE)) != std::string::npos;) {
        const size_t before = text.rfind('\n', at);
        const size_t start = before == std::string::npos ? 0 : before + 1;
        const size_t end = text.find('\n', at);
        text.erase(start, end == std::string::npos ? end : end + 1 - start);
    }
}

} // namespace xscreensaver
