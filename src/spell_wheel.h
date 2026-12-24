#pragma once

#include <cstdint>

namespace wheel {

// Tells whether a character has the spell wheel open.
bool Open(uint8_t* character);

// Moves a player's pointer on the wheel by mouse counts.
void Point(int player, float x, float y);

// Forgets a player's pointer.
void Reset(int player);

// Hooks the spell wheel.
bool Install();

}  // namespace wheel
