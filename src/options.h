#pragma once

namespace options {

// Adds the sensitivity rows to the game's options menu.
bool Install(void (*save)(const char* key, int percent));

}  // namespace options
