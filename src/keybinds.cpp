#include "keybinds.h"

#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "game.h"
#include "hook.h"

namespace keybinds {
namespace {

// One row of the Control Setup screen.
struct Row {
  uint8_t type, entry, label, flags;
  float highlight;
};

constexpr int kMaxRows = 32;
constexpr uint8_t kCameraEntry = 21;    // First entry after the game's own 21.
constexpr uint8_t kCameraLabel = 29;    // Label slot the screen leaves unused.
constexpr uint8_t kRowOptional = 0x08;  // Marks a row that needs no binding.
constexpr int kCaptureCall = 27;        // Scan mode for capturing a binding.
constexpr char kCameraLabelText[] = "Camera toggle";

Row rows[kMaxRows];
int rowCount, cameraRow = -1;
Binding live[kSlots];
Binding edit[2];  // Unsaved binding of each player.
std::string savePath;

constexpr Binding kDefaultKey{7, 0, 0x3B};   // F1
constexpr Binding kDefaultButton{1, 0, 18};  // Left stick click

// A default binding that replaces the game's own.
struct KeyDefault {
  int slot, entry;
  Binding binding;
};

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
    // Player 2 on the arrow keys and the mouse.
    {6, game::kEntryJump, {7, 0, 0x52}},               // Numpad 0
    {6, game::kEntryAction, {4, 0, kLeftClick}},
    {6, game::kEntryPreviousCharacter, {7, 0, 0x4F}},  // Numpad 1
    {6, game::kEntryNextCharacter, {7, 0, 0x50}},      // Numpad 2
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

template <class T>
T& Field(uintptr_t base, int offset) {
  return *reinterpret_cast<T*>(base + offset);
}

uintptr_t Screen() { return game::Base() + game::kControlScreen; }
bool IsKeyboard(int slot) { return slot >= game::kPadSlots && slot < kSlots; }
bool ValidSlot(int slot) { return slot >= 0 && slot < kSlots; }
const Binding& Default(int slot) { return IsKeyboard(slot) ? kDefaultKey : kDefaultButton; }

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
  for (int slot = 0; slot < kSlots; ++slot) live[slot] = Default(slot);
  FILE* file = fopen(savePath.c_str(), "rb");
  if (!file) return;
  Binding saved[kSlots];
  if (fread(saved, sizeof(saved), 1, file) == 1) memcpy(live, saved, sizeof(live));
  fclose(file);
}

void Save() {
  FILE* file = fopen(savePath.c_str(), "wb");
  if (!file) return;
  fwrite(live, sizeof(live), 1, file);
  fclose(file);
}

// Adds the camera row after the game's last binding row.
void BuildRows() {
  auto source = reinterpret_cast<const Row*>(game::Base() + game::kControlRows);
  rowCount = 0;
  for (int i = 0; rowCount < kMaxRows - 2; ++i) {
    if (source[i].label == 0xFF || source[i].type != 0) {
      if (cameraRow < 0) {
        cameraRow = rowCount;
        rows[rowCount++] = Row{0, kCameraEntry, kCameraLabel, 0, 0.0f};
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
}

int64_t __fastcall OnInit(int64_t a1) {
  SetDefaults();
  int64_t result = reinterpret_cast<InitFn>(game::Base() + game::kControlInit)(a1);
  game::At<const char*>(game::kControlLabels + 8 * kCameraLabel) = kCameraLabelText;
  Field<Row*>(Screen(), game::kScreenRows) = rows;
  Field<int>(Screen(), game::kScreenRowCount) = rowCount;
  Field<int>(Screen(), game::kScreenCursor) = 0;
  return result;
}

// Skips the camera row in the required bindings check.
char __fastcall OnRequired(int64_t screen) {
  if (cameraRow >= 0) rows[cameraRow].flags |= kRowOptional;
  char result = reinterpret_cast<RequiredFn>(game::Base() + game::kBindingsRequired)(screen);
  if (cameraRow >= 0) rows[cameraRow].flags &= ~kRowOptional;
  return result;
}

// Captures a press for the camera row.
int __fastcall OnCapture(int64_t manager, int mask, int64_t mode, uint32_t* out) {
  int result = reinterpret_cast<CaptureFn>(game::Base() + game::kBindingCapture)(manager, mask, mode, out);
  if (mode != kCaptureCall || result < 0 || !out) return result;
  uintptr_t screen = Screen();
  int cursor = Field<int>(screen, game::kScreenCursor);
  auto list = Field<Row*>(screen, game::kScreenRows);
  int player = Field<int8_t>(screen, game::kScreenPlayer);
  if (!list || cursor < 0 || cursor >= Field<int>(screen, game::kScreenRowCount) || player < 0 || player > 1)
    return result;
  bool mine = list[cursor].type == 0 && list[cursor].entry == kCameraEntry;
  int slot = result;
  if (IsKeyboard(slot)) slot = (player != Field<int8_t>(manager, game::kInputPrimaryPlayer)) + 4 + 2 * player;
  if (slot != Field<int16_t>(screen, game::kScreenSlots + 2 * player)) return mine ? -1 : result;
  Binding pressed = FromRaw(*out);
  if (!mine) {
    if (Raw(edit[player]) == Raw(pressed)) edit[player] = Binding{};
    return result;
  }
  auto entries = reinterpret_cast<uint32_t*>(manager + game::kEditMappings + game::kMappingSize * player);
  for (int i = 0; i < game::kMappingEntries; ++i)
    if (entries[i] == Raw(pressed)) entries[i] = 0;
  edit[player] = pressed;
  Field<int>(screen, game::kScreenState) = 0;
  Field<int>(screen, game::kScreenDelayReset) = 3;
  Field<int>(screen, game::kScreenDelay) = 3;
  if (!OnRequired(static_cast<int64_t>(screen))) Field<uint8_t>(screen, game::kScreenWarning) = 0;
  return -1;
}

// Writes the name of the camera binding.
void __fastcall OnName(int64_t manager, int slot, int entry, char* out, int player, char parenthesised) {
  auto name = reinterpret_cast<NameFn>(game::Base() + game::kBindingName);
  if (entry != kCameraEntry || player < 0 || player > 1) return name(manager, slot, entry, out, player, parenthesised);
  auto cell = reinterpret_cast<uint32_t*>(manager + game::kEditMappings + game::kMappingSize * player);
  uint32_t saved = *cell;
  *cell = Raw(edit[player]);
  name(manager, slot, 0, out, player, parenthesised);
  *cell = saved;
}

// Resets the selected player's camera binding.
int64_t __fastcall OnDefaults(int64_t dst, int64_t src, char flag) {
  int64_t result = reinterpret_cast<DefaultsFn>(game::Base() + game::kMappingDefaults)(dst, src, flag);
  int player = Field<int8_t>(Screen(), game::kScreenPlayer);
  if (player >= 0 && player < 2) {
    int slot = Field<int16_t>(Screen(), game::kScreenSlots + 2 * player);
    edit[player] = ValidSlot(slot) ? Default(slot) : Binding{};
  }
  return result;
}

// Loads the camera binding of a device slot.
int64_t __fastcall OnLoad(int64_t manager, int64_t slot, uint32_t player) {
  int64_t result = reinterpret_cast<LoadFn>(game::Base() + game::kMappingLoad)(manager, slot, player);
  if (player < 2) edit[player] = ValidSlot(static_cast<int>(slot)) ? live[slot] : Binding{};
  return result;
}

// Saves the edited camera binding.
int64_t __fastcall OnApply(int64_t manager, int slot, int player) {
  int64_t result = reinterpret_cast<ApplyFn>(game::Base() + game::kMappingApply)(manager, slot, player);
  if (player >= 0 && player < 2 && ValidSlot(slot)) {
    live[slot] = edit[player];
    Save();
  }
  return result;
}

// Reads a keyboard slot without the camera key.
int64_t __fastcall OnPoll(int64_t manager, int slot, uint32_t* out) {
  auto poll = reinterpret_cast<PollFn>(game::Base() + game::kKeyboardPoll);
  uintptr_t devices = game::At<uintptr_t>(game::kDeviceManager);
  uintptr_t keyboard = devices ? Field<uintptr_t>(devices, game::kKeyboardDevice) : 0;
  if (!keyboard || !IsKeyboard(slot)) return poll(manager, slot, out);

  // The game treats F1 and F2 as Start.
  const Binding& camera = live[slot];
  bool hide = camera.kind == 7 && camera.code >= 0 && camera.code < 256;
  uint8_t* key = hide ? &Field<uint8_t>(keyboard, game::kKeyboardPressed + camera.code) : nullptr;
  uint8_t pressed = key ? *key : 0;
  if (key) *key = 0;

  // A left click already confirms in menus.
  auto& action = Field<Binding>(manager, game::kLiveMappings + game::kMappingSize * slot + 4 * game::kEntryAction);
  Binding bound = action;
  bool menu = Field<uint8_t>(manager, game::kInputMenuMode) != 0;
  if (menu && action.kind == 4 && action.code == kLeftClick) action.code = kMiddleClick;

  int64_t result = poll(manager, slot, out);
  action = bound;
  if (key) *key = pressed;
  return result;
}

// Adds the camera bindings to the screen's checksum.
int64_t __fastcall OnHash(int64_t manager) {
  auto result = static_cast<uint32_t>(reinterpret_cast<HashFn>(game::Base() + game::kMappingHash)(manager));
  result ^= Raw(edit[0]) * 0x9E3779B1u;
  result ^= Raw(edit[1]) * 0x85EBCA77u;
  return result;
}

}  // namespace

bool Install(const std::string& path) {
  savePath = path;
  Load();
  BuildRows();
  uintptr_t base = game::Base();
  bool ok = hook::Call(base + game::kControlInitCall, base + game::kControlInit, reinterpret_cast<void*>(OnInit));
  ok &= hook::Call(base + game::kKeyboardPollCall, base + game::kKeyboardPoll, reinterpret_cast<void*>(OnPoll));
  ok &= hook::Call(base + game::kBindingCaptureCall, base + game::kBindingCapture, reinterpret_cast<void*>(OnCapture));
  for (uintptr_t site : game::kBindingNameCalls)
    ok &= hook::Call(base + site, base + game::kBindingName, reinterpret_cast<void*>(OnName));
  ok &= hook::Call(base + game::kMappingDefaultsCall, base + game::kMappingDefaults, reinterpret_cast<void*>(OnDefaults));
  for (uintptr_t site : game::kMappingLoadCalls)
    ok &= hook::Call(base + site, base + game::kMappingLoad, reinterpret_cast<void*>(OnLoad));
  ok &= hook::Call(base + game::kMappingApplyCall, base + game::kMappingApply, reinterpret_cast<void*>(OnApply));
  for (uintptr_t site : game::kMappingHashCalls)
    ok &= hook::Call(base + site, base + game::kMappingHash, reinterpret_cast<void*>(OnHash));
  for (uintptr_t site : game::kBindingsRequiredCalls)
    ok &= hook::Call(base + site, base + game::kBindingsRequired, reinterpret_cast<void*>(OnRequired));
  return ok;
}

bool Down(int slot, const uint8_t* device) {
  if (!ValidSlot(slot)) return false;
  const Binding& b = live[slot];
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

int Key(int slot) {
  if (!IsKeyboard(slot) || live[slot].kind != 7) return 0;
  UINT code = live[slot].code;
  if (code & 0x80) code = 0xE000 | (code & 0x7F);  // Marks an extended key.
  return static_cast<int>(MapVirtualKeyA(code, MAPVK_VSC_TO_VK_EX));
}

int Button(int slot) {
  const Binding& b = ValidSlot(slot) ? live[slot] : kDefaultButton;
  return b.kind == 1 ? b.code : -1;
}

}  // namespace keybinds
