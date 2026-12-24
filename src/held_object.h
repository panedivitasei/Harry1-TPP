#pragma once

#include <cstdint>

namespace held {

constexpr float kSightHeight = 1.05f;  // Height above the feet that a carried object turns around.

// Installs the steering hooks.
bool Install();

// Finds where the object a character is levitating will be after some seconds.
bool Position(uint8_t* character, float seconds, float* out);

// Hands every held object back to the game.
void BeginFrame();

// Steers a player's held object along the view.
void Steer(int player, float yaw, bool mouse, bool rotate);

// Moves a player's held object on the screen.
void Move(int player, float right, float up);

// Tells whether a player's held object moves with its caster.
bool Carried(int player);

}  // namespace held
