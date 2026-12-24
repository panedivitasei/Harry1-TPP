#pragma once

#include <windows.h>

#include <cstdint>

#include "keybinds.h"

namespace input {

// Installs the cursor hooks.
void Install(HMODULE game);

// Sets the function that finds DirectInput8Create.
void SetDirectInput(void* (*resolve)());

// Returns the game window while it is in front.
HWND GameWindow();

// Returns a player's device slot.
int Slot(int player);
uint8_t* DeviceForSlot(int slot);

// Checks whether a menu is open.
bool MenuOpen();

// Reads the mouse for this frame.
void BeginFrame();

// Reads a player's camera input.
void Look(int player, float& stickX, float& stickY, float& mouseX, float& mouseY);

// Checks whether a player holds the key for turning an object.
bool RotateHeld(int player);

// Returns true once per press of a binding.
bool Pressed(keybinds::Action action, int player);

// Returns a bit mask of the device slots that a player uses.
uint32_t Slots(int player);

// Reads the controls that move a player's freecam.
void Fly(int player, float& right, float& up, float& forward);

// Locks the cursor for mouse look.
void Capture(bool on);

// Keeps the cursor hidden during play.
void Gameplay();

}  // namespace input
