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

struct Row {
  const char* label;
  const char* key;  // Name of the setting in the ini.
  float orbit::Settings::*value;
};

constexpr Row kRows[] = {
    {"Mouse Sensitivity", "MouseSensitivity", &orbit::Settings::mouseSensitivity},
    {"Gamepad Sensitivity", "GamepadSensitivity", &orbit::Settings::gamepadSensitivity},
};
constexpr int kRowCount = ARRAYSIZE(kRows);

// Sensitivities are stored in percent.
constexpr int kLowest = 10;
constexpr int kHighest = 500;
constexpr int kDefault = 100;
constexpr int kStep = 10;

int firstRow = INT_MAX;  // Menu row of the first sensitivity.
void (*savePercent)(const char* key, int percent);

int Percent(const Row& row) { return static_cast<int>(std::lround(orbit::Current().*row.value * 100.0f)); }

void SetPercent(const Row& row, int percent) {
  if (percent == Percent(row)) return;
  orbit::Settings settings = orbit::Current();
  settings.*row.value = percent / 100.0f;
  orbit::Reload(settings);
  savePercent(row.key, percent);
}

// Moves a sensitivity to the next multiple of the step.
void Move(const Row& row, bool up) {
  int percent = Percent(row);
  int next = up ? percent / kStep * kStep + kStep : (percent + kStep - 1) / kStep * kStep - kStep;
  SetPercent(row, std::clamp(next, kLowest, kHighest));
}

// Draws the sensitivities above the Control Configuration row.
int64_t __fastcall OnControlRow(uint8_t* menu, char* text) {
  auto add = reinterpret_cast<AddRowFn>(game::Base() + game::kMenuAddRow);
  firstRow = *reinterpret_cast<const int*>(menu + game::kMenuRowsDrawn);
  for (const Row& row : kRows) {
    char line[64];
    snprintf(line, sizeof(line), "%s: %.1f", row.label, orbit::Current().*row.value);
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
    if (left != right) Move(kRows[index], right);
  }
  int64_t result = reinterpret_cast<InputFn>(game::Base() + game::kOptionsInput)(menu, unused);
  selected = row;
  return result;
}

// Runs when the player confirms Reset to Defaults.
int64_t __fastcall OnDefaults(void* settings) {
  for (const Row& row : kRows) SetPercent(row, kDefault);
  return reinterpret_cast<DefaultsFn>(game::Base() + game::kOptionsDefaults)(settings);
}

}  // namespace

bool Install(void (*save)(const char* key, int percent)) {
  savePercent = save;
  uintptr_t base = game::Base();
  return hook::Pointer(base + game::kOptionsInputSlot, base + game::kOptionsInput, reinterpret_cast<void*>(OnInput)) &&
         hook::Call(base + game::kOptionsControlRowCall, base + game::kMenuAddRow,
                    reinterpret_cast<void*>(OnControlRow)) &&
         hook::Call(base + game::kOptionsDefaultsCall, base + game::kOptionsDefaults,
                    reinterpret_cast<void*>(OnDefaults));
}

}  // namespace options
