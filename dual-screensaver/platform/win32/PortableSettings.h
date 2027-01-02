#pragma once
#include <filesystem>
#include <optional>

// The portable version has a DualSaver.ini next to the program, which then holds the settings
// instead of the registry. Nothing when there is no such file.
std::optional<std::filesystem::path> PortableSettingsFile();
