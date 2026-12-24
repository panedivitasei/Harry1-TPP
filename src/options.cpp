#include "options.h"

#include <windows.h>

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstdio>

#include "game.h"
#include "hook.h"
#include "orbit_camera.h"

namespace options {
namespace {

using AddRowFn = int64_t(__fastcall*)(uint8_t* menu, char* text);
using InputFn = int64_t(__fastcall*)(uint8_t* menu, int64_t unused);
using DefaultsFn = int64_t(__fastcall*)(void* settings);
using SoundIndexFn = int(__fastcall*)(int id);

struct Row {
  const char* label;
  const char* section;  // Place of the setting in the ini.
  const char* key;
  float orbit::Settings::*sensitivity;
  bool orbit::Settings::*toggle;  // Set for a row that is on or off.
  int initial;                    // Value after Reset to Defaults.
};

constexpr Row kRows[] = {
    {"Mouse Sensitivity", "Camera", "MouseSensitivity", &orbit::Settings::mouseSensitivity, nullptr, 100},
    {"Gamepad Sensitivity", "Camera", "GamepadSensitivity", &orbit::Settings::gamepadSensitivity, nullptr, 100},
    {"Leviosa Sensitivity", "Leviosa", "Sensitivity", &orbit::Settings::leviosaSensitivity, nullptr, 50},
    {"Leviosa Collision", "Leviosa", "Collision", nullptr, &orbit::Settings::leviosaCollision, 1},
};
constexpr int kRowCount = ARRAYSIZE(kRows);

// Sensitivities are stored in percent.
constexpr int kLowest = 10;
constexpr int kHighest = 500;
constexpr int kStep = 10;

int firstRow = INT_MAX;  // Menu row of the first added row.
void (*saveSetting)(const char* section, const char* key, int value);

// Returns a percentage or the state of a toggle.
int Value(const Row& row) {
  if (row.toggle) return orbit::Current().*row.toggle;
  return static_cast<int>(std::lround(orbit::Current().*row.sensitivity * 100.0f));
}

void SetValue(const Row& row, int value) {
  if (value == Value(row)) return;
  orbit::Settings settings = orbit::Current();
  if (row.toggle)
    settings.*row.toggle = value != 0;
  else
    settings.*row.sensitivity = value / 100.0f;
  orbit::Reload(settings);
  saveSetting(row.section, row.key, value);
  if (!row.toggle) return;  // The game's own number rows are silent.
  auto sound = reinterpret_cast<SoundIndexFn>(game::Base() + game::kSoundIndex);
  game::At<int>(game::kMenuSound) = sound(game::kToggleSound);
}

// Moves a sensitivity to the next multiple of the step.
void Move(const Row& row, bool up) {
  int percent = Value(row);
  int next = up ? percent / kStep * kStep + kStep : (percent + kStep - 1) / kStep * kStep - kStep;
  SetValue(row, std::clamp(next, kLowest, kHighest));
}

// Draws the added rows above the Control Configuration row.
int64_t __fastcall OnControlRow(uint8_t* menu, char* text) {
  auto add = reinterpret_cast<AddRowFn>(game::Base() + game::kMenuAddRow);
  firstRow = *reinterpret_cast<const int*>(menu + game::kMenuRowsDrawn);
  for (const Row& row : kRows) {
    char line[64];
    if (row.toggle)
      snprintf(line, sizeof(line), "%s: %s", row.label, Value(row) ? "On" : "Off");
    else
      snprintf(line, sizeof(line), "%s: %.1f", row.label, orbit::Current().*row.sensitivity);
    add(menu, line);
  }
  return add(menu, text);
}

// Runs with the input of the options menu.
int64_t __fastcall OnInput(uint8_t* menu, int64_t unused) {
  int& selected = *reinterpret_cast<int*>(menu + game::kMenuSelectedRow);
  int row = selected;
  int index = row - firstRow;
  if (index >= kRowCount) {
    selected = row - kRowCount;  // The game does not count the added rows.
  } else if (index >= 0) {
    selected = -1;  // Matches none of the game's rows.
    bool left = *reinterpret_cast<const int*>(menu + game::kMenuLeft) != 0;
    bool right = *reinterpret_cast<const int*>(menu + game::kMenuRight) != 0;
    bool chosen = *reinterpret_cast<const int*>(menu + game::kMenuChosen) != 0;
    const Row& changed = kRows[index];
    if (changed.toggle && (left || right || chosen))
      SetValue(changed, !Value(changed));
    else if (!changed.toggle && left != right)
      Move(changed, right);
  }
  int64_t result = reinterpret_cast<InputFn>(game::Base() + game::kOptionsInput)(menu, unused);
  selected = row;
  return result;
}

// Runs when the player confirms Reset to Defaults.
int64_t __fastcall OnDefaults(void* settings) {
  for (const Row& row : kRows) SetValue(row, row.initial);
  return reinterpret_cast<DefaultsFn>(game::Base() + game::kOptionsDefaults)(settings);
}

}  // namespace

bool Install(void (*save)(const char* section, const char* key, int value)) {
  saveSetting = save;
  uintptr_t base = game::Base();
  return hook::Pointer(base + game::kOptionsInputSlot, base + game::kOptionsInput, reinterpret_cast<void*>(OnInput)) &&
         hook::Call(base + game::kOptionsControlRowCall, base + game::kMenuAddRow,
                    reinterpret_cast<void*>(OnControlRow)) &&
         hook::Call(base + game::kOptionsDefaultsCall, base + game::kOptionsDefaults,
                    reinterpret_cast<void*>(OnDefaults));
}

}  // namespace options
