#include "keybinds.h"

#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "game.h"
#include "hook.h"
#include "input.h"

namespace keybinds {
namespace {

// One row of the Control Setup screen.
struct Row {
  uint8_t type, entry, label, flags;
  float highlight;
};

constexpr int kMaxRows = 32;
constexpr uint8_t kFirstEntry = 21;     // First entry after the game's own 21.
constexpr uint8_t kLabels[kActions] = {29, 44};  // Label slots the screen leaves unused.
constexpr uint8_t kRowOptional = 0x08;  // Marks a row that needs no binding.
constexpr int kCaptureCall = 27;        // Scan mode for capturing a binding.
constexpr const char* kLabelTexts[kActions] = {"Camera toggle", "Freecam"};

Row rows[kMaxRows];
int rowCount, firstRow = -1;
Binding live[kActions][kSlots];
Binding edit[kActions][2];  // Unsaved bindings of each player.
uint32_t frozen;            // Bit mask of the stopped slots.
Buttons polled[kSlots];     // Last read of each slot.
uint32_t kept[kSlots];      // Buttons held since a slot stopped.
std::string savePath;

constexpr Binding kDefaultKeys[kActions] = {{7, 0, 0x3B}, {7, 0, 0x3D}};  // F1 and F3
constexpr Binding kDefaultButtons[kActions] = {{1, 0, 18}, {1, 0, 19}};    // Left and right stick click

// A default binding that replaces the game's own.
struct KeyDefault {
  int slot, entry;
  Binding binding;
};

constexpr int kSecondKeyboard = 6;  // Keyboard slot of player 2 with the mouse.
constexpr int kLeftClick = 0, kMiddleClick = 2;

constexpr KeyDefault kKeyDefaults[] = {
    // Player 1 on WASD and the mouse.
    {4, game::kEntrySwitch, {7, 0, 0x21}},             // F
    {4, game::kEntryJump, {7, 0, 0x39}},               // Space
    {4, game::kEntryAction, {4, 0, kLeftClick}},
    {4, game::kEntryPreviousCharacter, {7, 0, 0x02}},  // 1
    {4, game::kEntryNextCharacter, {7, 0, 0x03}},      // 2
    // Player 1 on WASD without the mouse.
    {5, game::kEntrySwitch, {7, 0, 0x21}},             // F
    {5, game::kEntryJump, {7, 0, 0x39}},               // Space
    {5, game::kEntryPreviousCharacter, {7, 0, 0x02}},  // 1
    {5, game::kEntryNextCharacter, {7, 0, 0x03}},      // 2
};

using InitFn = int64_t(__fastcall*)(int64_t);
using CaptureFn = int(__fastcall*)(int64_t manager, int mask, int64_t mode, uint32_t* out);
using NameFn = void(__fastcall*)(int64_t manager, int slot, int entry, char* out, int player, char parenthesised);
using DefaultsFn = int64_t(__fastcall*)(int64_t dst, int64_t src, char flag);
using LoadFn = int64_t(__fastcall*)(int64_t manager, int64_t slot, uint32_t player);
using ApplyFn = int64_t(__fastcall*)(int64_t manager, int slot, int player);
using HashFn = int64_t(__fastcall*)(int64_t manager);
using RequiredFn = char(__fastcall*)(int64_t screen);
using PollFn = int64_t(__fastcall*)(int64_t manager, int slot, uint32_t* out);
using ScreenLoadFn = int64_t(__fastcall*)(int64_t screen, int slot, int player);
using PrimaryFn = char(__fastcall*)(int64_t manager, int first, int second);
using JoinFn = int64_t(__fastcall*)(int64_t manager, int player, char title, int* out, uint32_t mask);
using InputFn = int64_t(__fastcall*)(int64_t manager, int slot, uint8_t* out);

template <class T>
T& Field(uintptr_t base, int offset) {
  return *reinterpret_cast<T*>(base + offset);
}

uintptr_t Screen() { return game::Base() + game::kControlScreen; }
bool IsKeyboard(int slot) { return slot >= game::kPadSlots && slot < kSlots; }
bool ValidSlot(int slot) { return slot >= 0 && slot < kSlots; }
const Binding& Default(int action, int slot) {
  return IsKeyboard(slot) ? kDefaultKeys[action] : kDefaultButtons[action];
}

// Returns the action of a row or -1 for a row of the game.
int RowAction(int entry) { return entry >= kFirstEntry && entry < kFirstEntry + kActions ? entry - kFirstEntry : -1; }

uint32_t Raw(const Binding& b) {
  uint32_t raw;
  memcpy(&raw, &b, sizeof(raw));
  return raw;
}

Binding FromRaw(uint32_t raw) {
  Binding b;
  memcpy(&b, &raw, sizeof(raw));
  return b;
}

void Load() {
  for (int action = 0; action < kActions; ++action)
    for (int slot = 0; slot < kSlots; ++slot) live[action][slot] = Default(action, slot);
  FILE* file = fopen(savePath.c_str(), "rb");
  if (!file) return;
  // Files of older versions hold fewer actions.
  for (int action = 0; action < kActions; ++action) {
    Binding saved[kSlots];
    if (fread(saved, sizeof(saved), 1, file) != 1) break;
    memcpy(live[action], saved, sizeof(saved));
  }
  fclose(file);
}

void Save() {
  FILE* file = fopen(savePath.c_str(), "wb");
  if (!file) return;
  fwrite(live, sizeof(live), 1, file);
  fclose(file);
}

// Adds the mod's rows after the game's last binding row.
void BuildRows() {
  auto source = reinterpret_cast<const Row*>(game::Base() + game::kControlRows);
  rowCount = 0;
  for (int i = 0; rowCount < kMaxRows - 1 - kActions; ++i) {
    if (source[i].label == 0xFF || source[i].type != 0) {
      if (firstRow < 0) {
        firstRow = rowCount;
        for (int action = 0; action < kActions; ++action)
          rows[rowCount++] = Row{0, static_cast<uint8_t>(kFirstEntry + action), kLabels[action], 0, 0.0f};
      }
    }
    rows[rowCount++] = source[i];
    if (source[i].label == 0xFF) break;
  }
  rowCount -= 1;  // Leaves out the end marker.
}

// Writes the new defaults into the game's tables.
void SetDefaults() {
  for (const KeyDefault& d : kKeyDefaults) {
    uintptr_t table = game::kKeyboardDefaults + game::kKeyboardDefaultsSize * (d.slot - game::kPadSlots);
    game::At<Binding>(table + sizeof(Binding) * d.entry) = d.binding;
  }
  // Player 2 gets the keys of player 1.
  for (int i = 0; i < 2; ++i) {
    uintptr_t table = game::kKeyboardDefaults + game::kKeyboardDefaultsSize * i;
    memcpy(&game::At<Binding>(table + 2 * game::kKeyboardDefaultsSize), &game::At<Binding>(table),
           sizeof(Binding) * game::kMappingEntries);
  }
}

int16_t* ScreenSlots() { return &Field<int16_t>(Screen(), game::kScreenSlots); }

// Takes the device away from a player on the screen.
void ClearDevice(int64_t manager, int player) {
  ScreenSlots()[player] = -1;
  Field<int16_t>(manager, game::kInputSlots + 2 * player) = -1;
  memset(&Field<Binding>(manager, game::kEditMappings + game::kMappingSize * player), 0,
         sizeof(Binding) * game::kMappingEntries);
  for (auto& bindings : edit) bindings[player] = Binding{};
}

// Checks whether a slot shares the keyboard with the player who had it first.
bool Muted(int slot) {
  if (!IsKeyboard(slot)) return false;
  int first = input::Slot(0), second = input::Slot(1);
  if (!IsKeyboard(first) || !IsKeyboard(second)) return false;
  return slot == ((first & 1) && !(second & 1) ? first : second);
}

// Moves the keyboard to the player who picks it.
int __fastcall OnDevicePick(int64_t manager, int mask, int64_t mode, uint32_t* out) {
  int result = reinterpret_cast<CaptureFn>(game::Base() + game::kBindingCapture)(manager, mask, mode, out);
  int player = Field<int8_t>(Screen(), game::kScreenPlayer);
  if (!IsKeyboard(result) || player < 0 || player > 1) return result;
  int16_t* slots = ScreenSlots();
  int other = 1 - player, old = slots[player];
  if (IsKeyboard(old) && !IsKeyboard(slots[other])) return result;
  if (IsKeyboard(slots[other])) {
    uint8_t* device = input::DeviceForSlot(old);
    if (device && device[game::kDeviceConnected]) {
      slots[other] = static_cast<int16_t>(old);
      reinterpret_cast<ScreenLoadFn>(game::Base() + game::kScreenLoad)(Screen(), old, other);
    } else {
      ClearDevice(manager, other);
    }
  }
  Field<int8_t>(manager, game::kInputPrimaryPlayer) = static_cast<int8_t>(player);
  return result;
}

// Lets player 2 turn the mouse back on.
char __fastcall OnMouseToggle(int64_t manager, int first, int second) {
  if (!IsKeyboard(first) && second == kSecondKeyboard + 1 &&
      Field<int8_t>(manager, game::kInputPrimaryPlayer) != 1) {
    second = kSecondKeyboard;
    ScreenSlots()[1] = kSecondKeyboard;
    reinterpret_cast<ScreenLoadFn>(game::Base() + game::kScreenLoad)(Screen(), second, 1);
  }
  return reinterpret_cast<PrimaryFn>(game::Base() + game::kPrimaryKeyboard)(manager, first, second);
}

// Stops a player from joining on a keyboard that is in use.
int64_t __fastcall OnJoin(int64_t manager, int player, char title, int* out, uint32_t mask) {
  int64_t result = reinterpret_cast<JoinFn>(game::Base() + game::kJoin)(manager, player, title, out, mask);
  if (!static_cast<int>(result) || !IsKeyboard(*out) || player < 0 || player > 1) return result;
  if (IsKeyboard(input::Slot(1 - player))) {
    *out = -1;
    return 0;
  }
  auto& primary = Field<int8_t>(manager, game::kInputPrimaryPlayer);
  if (primary == 1 - player) {
    primary = static_cast<int8_t>(player);
    *out = game::kPadSlots + 2 * player;
  }
  return result;
}

int64_t __fastcall OnInit(int64_t a1) {
  SetDefaults();
  int64_t result = reinterpret_cast<InitFn>(game::Base() + game::kControlInit)(a1);
  for (int action = 0; action < kActions; ++action)
    game::At<const char*>(game::kControlLabels + 8 * kLabels[action]) = kLabelTexts[action];
  Field<Row*>(Screen(), game::kScreenRows) = rows;
  Field<int>(Screen(), game::kScreenRowCount) = rowCount;
  Field<int>(Screen(), game::kScreenCursor) = 0;
  return result;
}

// Skips the mod's rows in the required bindings check.
char __fastcall OnRequired(int64_t screen) {
  for (int i = 0; firstRow >= 0 && i < kActions; ++i) rows[firstRow + i].flags |= kRowOptional;
  char result = reinterpret_cast<RequiredFn>(game::Base() + game::kBindingsRequired)(screen);
  for (int i = 0; firstRow >= 0 && i < kActions; ++i) rows[firstRow + i].flags &= ~kRowOptional;
  return result;
}

// Captures a press for the mod's rows.
int __fastcall OnCapture(int64_t manager, int mask, int64_t mode, uint32_t* out) {
  int result = reinterpret_cast<CaptureFn>(game::Base() + game::kBindingCapture)(manager, mask, mode, out);
  if (mode != kCaptureCall || result < 0 || !out) return result;
  uintptr_t screen = Screen();
  int cursor = Field<int>(screen, game::kScreenCursor);
  auto list = Field<Row*>(screen, game::kScreenRows);
  int player = Field<int8_t>(screen, game::kScreenPlayer);
  if (!list || cursor < 0 || cursor >= Field<int>(screen, game::kScreenRowCount) || player < 0 || player > 1)
    return result;
  int action = list[cursor].type == 0 ? RowAction(list[cursor].entry) : -1;
  int slot = result;
  if (IsKeyboard(slot)) slot = (player != Field<int8_t>(manager, game::kInputPrimaryPlayer)) + 4 + 2 * player;
  if (slot != Field<int16_t>(screen, game::kScreenSlots + 2 * player)) return action >= 0 ? -1 : result;
  Binding pressed = FromRaw(*out);
  for (auto& bindings : edit)
    if (Raw(bindings[player]) == Raw(pressed)) bindings[player] = Binding{};
  if (action < 0) return result;
  auto entries = reinterpret_cast<uint32_t*>(manager + game::kEditMappings + game::kMappingSize * player);
  for (int i = 0; i < game::kMappingEntries; ++i)
    if (entries[i] == Raw(pressed)) entries[i] = 0;
  edit[action][player] = pressed;
  Field<int>(screen, game::kScreenState) = 0;
  Field<int>(screen, game::kScreenDelayReset) = 3;
  Field<int>(screen, game::kScreenDelay) = 3;
  if (!OnRequired(static_cast<int64_t>(screen))) Field<uint8_t>(screen, game::kScreenWarning) = 0;
  return -1;
}

// Writes the names of the mod's bindings.
void __fastcall OnName(int64_t manager, int slot, int entry, char* out, int player, char parenthesised) {
  auto name = reinterpret_cast<NameFn>(game::Base() + game::kBindingName);
  int action = RowAction(entry);
  if (action < 0 || player < 0 || player > 1) return name(manager, slot, entry, out, player, parenthesised);
  auto cell = reinterpret_cast<uint32_t*>(manager + game::kEditMappings + game::kMappingSize * player);
  uint32_t saved = *cell;
  *cell = Raw(edit[action][player]);
  name(manager, slot, 0, out, player, parenthesised);
  *cell = saved;
}

// Resets the selected player's bindings of the mod.
int64_t __fastcall OnDefaults(int64_t dst, int64_t src, char flag) {
  int64_t result = reinterpret_cast<DefaultsFn>(game::Base() + game::kMappingDefaults)(dst, src, flag);
  int player = Field<int8_t>(Screen(), game::kScreenPlayer);
  if (player >= 0 && player < 2) {
    int slot = Field<int16_t>(Screen(), game::kScreenSlots + 2 * player);
    for (int action = 0; action < kActions; ++action)
      edit[action][player] = ValidSlot(slot) ? Default(action, slot) : Binding{};
  }
  return result;
}

// Loads the mod's bindings of a device slot.
int64_t __fastcall OnLoad(int64_t manager, int64_t slot, uint32_t player) {
  int64_t result = reinterpret_cast<LoadFn>(game::Base() + game::kMappingLoad)(manager, slot, player);
  for (int action = 0; player < 2 && action < kActions; ++action)
    edit[action][player] = ValidSlot(static_cast<int>(slot)) ? live[action][slot] : Binding{};
  return result;
}

// Saves the edited bindings of the mod.
int64_t __fastcall OnApply(int64_t manager, int slot, int player) {
  int64_t result = reinterpret_cast<ApplyFn>(game::Base() + game::kMappingApply)(manager, slot, player);
  if (player >= 0 && player < 2 && ValidSlot(slot)) {
    for (int action = 0; action < kActions; ++action) live[action][slot] = edit[action][player];
    Save();
  }
  return result;
}

// Reads a keyboard slot without the mod's keys.
int64_t __fastcall OnPoll(int64_t manager, int slot, uint32_t* out) {
  auto poll = reinterpret_cast<PollFn>(game::Base() + game::kKeyboardPoll);
  uintptr_t devices = game::At<uintptr_t>(game::kDeviceManager);
  uintptr_t keyboard = devices ? Field<uintptr_t>(devices, game::kKeyboardDevice) : 0;
  if (!keyboard || !IsKeyboard(slot)) return poll(manager, slot, out);

  // The game treats F1 and F2 as Start.
  uint8_t* key[kActions] = {};
  uint8_t pressed[kActions] = {};
  for (int i = 0; i < kActions; ++i) {
    const Binding& b = live[i][slot];
    if (b.kind != 7 || b.code < 0 || b.code >= 256) continue;
    key[i] = &Field<uint8_t>(keyboard, game::kKeyboardPressed + b.code);
    pressed[i] = *key[i];
    *key[i] = 0;
  }

  // A left click already confirms in menus.
  auto& action = Field<Binding>(manager, game::kLiveMappings + game::kMappingSize * slot + 4 * game::kEntryAction);
  Binding bound = action;
  bool menu = Field<uint8_t>(manager, game::kInputMenuMode) != 0;
  if (menu && action.kind == 4 && action.code == kLeftClick) action.code = kMiddleClick;

  int64_t result = poll(manager, slot, out);
  action = bound;
  for (int i = kActions - 1; i >= 0; --i)
    if (key[i]) *key[i] = pressed[i];
  return result;
}

// Stops the input of a player who flies the freecam.
int64_t __fastcall OnInput(int64_t manager, int slot, uint8_t* out) {
  int64_t result = reinterpret_cast<InputFn>(game::Base() + game::kInputPoll)(manager, slot, out);
  if (!ValidSlot(slot)) return result;
  polled[slot] = {};
  if (!static_cast<uint8_t>(result)) return result;
  auto& held = *reinterpret_cast<uint32_t*>(out + game::kPolledButtons);
  uint8_t* sticks = out + game::kPolledSticks;
  polled[slot].held = held;
  if (!IsKeyboard(slot)) {
    polled[slot].x = (sticks[0] - 128) / 127.0f;
    polled[slot].y = (128 - sticks[1]) / 127.0f;
  }
  bool menu = Field<uint8_t>(manager, game::kInputMenuMode) != 0;
  if (!menu && Muted(slot)) {
    held = 0;
    polled[slot].held = 0;
    return result;
  }
  if (menu || !(frozen >> slot & 1)) return result;
  held = kept[slot];
  if (!IsKeyboard(slot)) {
    memset(sticks, 128, 4);
    memset(out + game::kPolledTriggers, 0, 4);
  }
  return result;
}

// Adds the mod's bindings to the screen's checksum.
int64_t __fastcall OnHash(int64_t manager) {
  // Shows the keyboard for one player only.
  int16_t* slots = ScreenSlots();
  if (IsKeyboard(slots[0]) && IsKeyboard(slots[1])) {
    int loser = Muted(input::Slot(0)) || !IsKeyboard(input::Slot(0)) && IsKeyboard(input::Slot(1)) ? 0 : 1;
    if (input::Slot(loser) < 0) Field<int16_t>(Screen(), game::kScreenFirstSlots + 2 * loser) = -1;
    slots[loser] = -1;
  }
  for (int player = 0; player < 2; ++player)
    if (slots[player] < 0) ClearDevice(manager, player);
  auto result = static_cast<uint32_t>(reinterpret_cast<HashFn>(game::Base() + game::kMappingHash)(manager));
  for (auto& bindings : edit)
    for (const Binding& b : bindings) result = (result ^ Raw(b)) * 0x9E3779B1u;
  return result;
}

}  // namespace

bool Install(const std::string& path) {
  savePath = path;
  Load();
  BuildRows();
  uintptr_t base = game::Base();
  bool ok = hook::Call(base + game::kControlInitCall, base + game::kControlInit, reinterpret_cast<void*>(OnInit));
  ok &= hook::Call(base + game::kInputPollCall, base + game::kInputPoll, reinterpret_cast<void*>(OnInput));
  ok &= hook::Call(base + game::kKeyboardPollCall, base + game::kKeyboardPoll, reinterpret_cast<void*>(OnPoll));
  ok &= hook::Call(base + game::kBindingCaptureCall, base + game::kBindingCapture, reinterpret_cast<void*>(OnCapture));
  ok &= hook::Call(base + game::kDevicePickCall, base + game::kBindingCapture, reinterpret_cast<void*>(OnDevicePick));
  ok &= hook::Call(base + game::kMouseToggleCall, base + game::kPrimaryKeyboard,
                   reinterpret_cast<void*>(OnMouseToggle));
  ok &= hook::Call(base + game::kJoinCall, base + game::kJoin, reinterpret_cast<void*>(OnJoin));
  for (uintptr_t site : game::kBindingNameCalls)
    ok &= hook::Call(base + site, base + game::kBindingName, reinterpret_cast<void*>(OnName));
  ok &= hook::Call(base + game::kMappingDefaultsCall, base + game::kMappingDefaults,
                   reinterpret_cast<void*>(OnDefaults));
  for (uintptr_t site : game::kMappingLoadCalls)
    ok &= hook::Call(base + site, base + game::kMappingLoad, reinterpret_cast<void*>(OnLoad));
  ok &= hook::Call(base + game::kMappingApplyCall, base + game::kMappingApply, reinterpret_cast<void*>(OnApply));
  for (uintptr_t site : game::kMappingHashCalls)
    ok &= hook::Call(base + site, base + game::kMappingHash, reinterpret_cast<void*>(OnHash));
  for (uintptr_t site : game::kBindingsRequiredCalls)
    ok &= hook::Call(base + site, base + game::kBindingsRequired, reinterpret_cast<void*>(OnRequired));
  return ok;
}

bool Down(Action action, int slot, const uint8_t* device) {
  if (!ValidSlot(slot) || Muted(slot)) return false;
  const Binding& b = live[action][slot];
  uintptr_t devices = game::At<uintptr_t>(game::kDeviceManager);
  uintptr_t manager = game::At<uintptr_t>(game::kInputManager);
  if (!b.kind || !devices || !manager) return false;
  switch (b.kind) {
    case 1:
      return device && b.code >= 0 && b.code < 176 && device[game::kDeviceButtons + b.code] != 0;
    case 2:
    case 3: {
      if (!device || b.code < 0 || b.code >= 8) return false;
      float axis = *reinterpret_cast<const float*>(device + game::kDeviceAxes + 4 * b.code);
      return b.kind == 2 ? axis > 0.5f : axis < -0.5f;
    }
    case 4: {
      uintptr_t mouse = Field<uintptr_t>(devices, game::kMouseDevice);
      if (!mouse || b.code < 0 || b.code >= 128) return false;
      int at = Field<uint8_t>(manager, game::kInputMenuMode) ? 25 : 11;
      return Field<uint8_t>(mouse, at + b.code) != 0;
    }
    case 7: {
      uintptr_t keyboard = Field<uintptr_t>(devices, game::kKeyboardDevice);
      if (!keyboard || b.code < 0 || b.code >= 256) return false;
      return Field<uint8_t>(keyboard, 8 + b.code) != 0;
    }
  }
  return false;
}

int Key(Action action, int slot) {
  if (!IsKeyboard(slot) || live[action][slot].kind != 7) return 0;
  UINT code = live[action][slot].code;
  if (code & 0x80) code = 0xE000 | (code & 0x7F);  // Marks an extended key.
  return static_cast<int>(MapVirtualKeyA(code, MAPVK_VSC_TO_VK_EX));
}

Buttons Read(int slot) { return ValidSlot(slot) ? polled[slot] : Buttons{}; }

void Freeze(uint32_t slots) {
  for (int slot = 0; slot < kSlots; ++slot)
    if (slots & ~frozen & 1u << slot) kept[slot] = polled[slot].held & game::kPolledKept;
  frozen = slots;
}

}  // namespace keybinds
