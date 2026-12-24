#pragma once

namespace options {

// Adds the mod's rows to the game's options menu.
bool Install(void (*save)(const char* section, const char* key, int value));

}  // namespace options
