#include "spell_wheel.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "game.h"
#include "hook.h"

namespace wheel {
namespace {

using AimFn = int64_t(__fastcall*)(uint8_t* wheel, uint8_t* pad, int player);

constexpr float kPi = 3.14159265f;
constexpr float kReach = 240.0f;    // Mouse counts from the middle to the edge.
constexpr float kMiddle = 120.0f;   // Shorter movements pick nothing.
constexpr float kSlot = kPi / 4.0f;  // Angle between two spells.
constexpr float kKeep = 0.75f;      // Share of that angle that keeps the picked spell.
constexpr float kStickPush = 0.5f;  // The game's own limit for a pushed stick.

struct Pointer {
  float x = 0.0f, y = 0.0f;  // Mouse counts to the right and up.
  int slot = -1;             // Spell picked with the mouse.
  int stick = -1;            // Direction of the stick on the last tick.
};
Pointer pointers[2];

// Aims the wheel with the mouse in place of the stick.
int64_t __fastcall OnAim(uint8_t* wheel, uint8_t* pad, int player) {
  auto aim = reinterpret_cast<AimFn>(game::Base() + game::kWheelAim);
  if (player < 0 || player > 1) return aim(wheel, pad, player);
  Pointer& pointer = pointers[player];
  auto& angle = *reinterpret_cast<uint16_t*>(pad + game::kPadAngle);
  auto stick = reinterpret_cast<float*>(pad + game::kPadStickPush);
  int direction = -1;
  if (std::hypot(stick[0], stick[1]) > kStickPush) direction = static_cast<uint16_t>(angle + 4096) >> 13;
  if (direction >= 0 && direction != pointer.stick) pointer = {};  // A new stick direction wins.
  pointer.stick = direction;
  if (std::hypot(pointer.x, pointer.y) >= kMiddle) {
    float way = std::atan2(pointer.x, pointer.y);
    if (pointer.slot < 0 || std::fabs(std::remainder(way - pointer.slot * kSlot, 2.0f * kPi)) > kSlot * kKeep)
      pointer.slot = static_cast<int>(std::lround(way / kSlot)) & 7;
  }
  if (pointer.slot < 0) return aim(wheel, pad, player);

  uint16_t savedAngle = angle;
  const float savedStick[2] = {stick[0], stick[1]};
  angle = static_cast<uint16_t>(pointer.slot << 13);
  stick[0] = 1.0f;
  stick[1] = 0.0f;
  int64_t result = aim(wheel, pad, player);
  angle = savedAngle;
  memcpy(stick, savedStick, sizeof(savedStick));
  return result;
}

}  // namespace

bool Open(uint8_t* character) {
  int choosing = game::At<int>(game::kWheelState);
  return character && choosing >= 0 && *reinterpret_cast<int16_t*>(character + game::kCharacterState) == choosing;
}

void Point(int player, float x, float y) {
  Pointer& pointer = pointers[player];
  pointer.x += x;
  pointer.y -= y;
  float length = std::hypot(pointer.x, pointer.y);
  if (length <= kReach) return;
  pointer.x *= kReach / length;
  pointer.y *= kReach / length;
}

void Reset(int player) { pointers[player] = {}; }

bool Install() {
  return hook::Call(game::Base() + game::kWheelAimCall, game::Base() + game::kWheelAim,
                    reinterpret_cast<void*>(OnAim));
}

}  // namespace wheel
