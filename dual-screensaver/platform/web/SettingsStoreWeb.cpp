#include "SettingsStore.h"

// The page keeps settings in localStorage and applies them with ds_set.
std::unique_ptr<SettingsStore> OpenSettingsStore(bool) {
    return nullptr;
}
