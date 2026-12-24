#pragma once

#include <cstdint>
#include <string>

namespace keybinds {

// A binding in the game's own format.
struct Binding {
  uint8_t kind = 0, pad = 0;  // 1 button, 2 positive axis, 3 negative axis, 4 mouse button, 7 key
  int16_t code = 0;
};

constexpr int kSlots = 8;  // Four pads and four keyboards.

// The mod's own actions.
enum Action { kCameraToggle, kFreecam, kActions };

// Adds the mod's rows to Control Setup.
bool Install(const std::string& path);

// Checks whether a slot's binding is held.
bool Down(Action action, int slot, const uint8_t* device);

// Returns the virtual-key code of a keyboard's binding.
int Key(Action action, int slot);

// Returns the device button index of a pad's binding.
int Button(Action action, int slot);

// Buttons and left stick of a device slot.
struct Buttons {
  uint32_t held = 0;
  float x = 0.0f, y = 0.0f;
};

// Returns what a slot pressed on the last read.
Buttons Read(int slot);

// Stops new input from the slots in a bit mask.
void Freeze(uint32_t slots);

}  // namespace keybinds
