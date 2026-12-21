#include "cutscene.h"

#include <cstdint>

#include "game.h"

namespace cutscene {

// Sets the game's allowcutskip flag.
void AllowSkip() { game::At<uint8_t>(game::kAllowCutSkip) = 1; }

bool Playing() { return game::At<uintptr_t>(game::kCutscene) != 0; }

}  // namespace cutscene
