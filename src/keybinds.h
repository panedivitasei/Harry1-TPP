#pragma once

#include <cstdint>
#include <string>

namespace keybinds {

// A binding in the game's own format.
struct Binding {
  uint8_t kind = 0, pad = 0;  // 1 button, 2 positive axis, 3 negative axis, 4 DirectInput button, 7 key
  int16_t code = 0;
};

constexpr int kSlots = 8;  // Four pads and four keyboards.

// Adds a "Camera toggle" row to Control Setup.
bool Install(const std::string& ini, int keyScancode, int padButton);

// Checks whether a slot's camera toggle is held.
bool Down(int slot, const uint8_t* device);

}  // namespace keybinds
