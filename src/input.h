#pragma once

#include <windows.h>

#include <cstdint>

namespace input {

// Installs the cursor hooks and the default toggle buttons.
void Install(HMODULE game, int toggleKey, WORD togglePad);

// Sets the function that finds DirectInput8Create.
void SetDirectInput(void* (*resolve)());

// Returns the game window while it is in front.
HWND GameWindow();

// Returns a player's device slot.
int Slot(int player);
uint8_t* DeviceForSlot(int slot);

// Returns the device button index of an XInput button.
int ButtonCode(WORD mask);

// Reads the mouse for this frame.
void BeginFrame();

// Reads a player's camera input.
void Look(int player, float& stickX, float& stickY, float& mouseX, float& mouseY);

// Returns true once per press of the camera toggle.
bool TogglePressed(int player);

// Locks the cursor for mouse look.
void Capture(bool on);

// Keeps the cursor hidden during play.
void Gameplay();

}  // namespace input
