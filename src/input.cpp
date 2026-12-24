#include "input.h"

#define DIRECTINPUT_VERSION 0x0800
#include <dinput.h>
#include <xinput.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>

#include "game.h"
#include "hook.h"
#include "keybinds.h"

#ifndef DIDFT_OPTIONAL
#define DIDFT_OPTIONAL 0x80000000
#endif

namespace input {
namespace {

bool held[keybinds::kActions][2];

// The cursor is updated from the game's message loop.
using PeekMessageFn = BOOL(WINAPI*)(LPMSG, HWND, UINT, UINT, UINT);
using ClipCursorFn = BOOL(WINAPI*)(const RECT*);
PeekMessageFn gamePeekMessage;
ClipCursorFn gameClipCursor;
volatile bool wantCapture;            // Set by the game thread during mouse look.
volatile DWORD lastCapture;           // Time of the last mouse look.
volatile DWORD lastGameplay;          // Time of the last frame of play.
constexpr DWORD kGameplayHold = 150;  // Milliseconds before the cursor returns.
constexpr DWORD kMenuSettle = 500;    // Milliseconds before a new menu follows the mouse.
constexpr float kMouseStill = 0.25f;  // Seconds before the game treats the mouse as still.
bool menuWasSelected;                 // Set if the last frame ended with a selected option.
bool hidden;                          // Set while the cursor is hidden.
bool captured;
DWORD lastClip;

BOOL WINAPI OnPeekMessage(LPMSG msg, HWND window, UINT first, UINT last, UINT remove) {
  DWORD now = GetTickCount();
  HWND front = GameWindow();
  bool on = front && wantCapture && now - lastCapture < kGameplayHold;
  bool hide = on || (front && lastGameplay && now - lastGameplay < kGameplayHold);
  if (hide != hidden) {
    if (hide) while (ShowCursor(FALSE) >= 0) {}
    else while (ShowCursor(TRUE) < 0) {}
    hidden = hide;
  }
  if (on != captured) {
    if (!on) gameClipCursor(nullptr);
    captured = on;
  }
  if (on && now - lastClip >= 16) {  // Pins the cursor to the middle of the window.
    lastClip = now;
    RECT r;
    if (GetClientRect(front, &r)) {
      POINT centre{(r.right - r.left) / 2, (r.bottom - r.top) / 2};
      ClientToScreen(front, &centre);
      RECT pin{centre.x, centre.y, centre.x + 1, centre.y + 1};
      gameClipCursor(&pin);
    }
  }
  return gamePeekMessage(msg, window, first, last, remove);
}

// Ignores the game's clip calls during mouse look.
BOOL WINAPI OnClipCursor(const RECT* rect) {
  if (captured) return TRUE;
  return gameClipCursor(rect);
}

// Stops a door menu's second reset from repeating the hover sound.
void __fastcall OnDoorMenuReset() {
  reinterpret_cast<void(__fastcall*)()>(game::Base() + game::kMenuReset)();
  game::At<uint8_t>(game::kMenuWasSelected) = menuWasSelected;
}

// The mod reads the mouse through its own DirectInput device.
using CreateFn = HRESULT(WINAPI*)(HINSTANCE, DWORD, REFIID, LPVOID*, LPUNKNOWN);
IDirectInput8W* directInput;
IDirectInputDevice8W* mouse;
HWND mouseWindow;
void* (*resolveDirectInput)();

// Data format for DIMOUSESTATE.
DIOBJECTDATAFORMAT mouseObjects[] = {
    {&GUID_XAxis, 0, DIDFT_AXIS | DIDFT_ANYINSTANCE, 0},
    {&GUID_YAxis, 4, DIDFT_AXIS | DIDFT_ANYINSTANCE, 0},
    {&GUID_ZAxis, 8, DIDFT_AXIS | DIDFT_ANYINSTANCE | DIDFT_OPTIONAL, 0},
    {nullptr, 12, DIDFT_BUTTON | DIDFT_ANYINSTANCE | DIDFT_OPTIONAL, 0},
    {nullptr, 13, DIDFT_BUTTON | DIDFT_ANYINSTANCE | DIDFT_OPTIONAL, 0},
    {nullptr, 14, DIDFT_BUTTON | DIDFT_ANYINSTANCE | DIDFT_OPTIONAL, 0},
    {nullptr, 15, DIDFT_BUTTON | DIDFT_ANYINSTANCE | DIDFT_OPTIONAL, 0},
};
DIDATAFORMAT mouseFormat = {sizeof(DIDATAFORMAT), sizeof(DIOBJECTDATAFORMAT), DIDF_RELAXIS, sizeof(DIMOUSESTATE),
                            ARRAYSIZE(mouseObjects), mouseObjects};

void Attach(void* create) {
  if (directInput || !create) return;
  reinterpret_cast<CreateFn>(create)(GetModuleHandleW(nullptr), DIRECTINPUT_VERSION, IID_IDirectInput8W,
                                     reinterpret_cast<void**>(&directInput), nullptr);
}

// Opens the mouse for the game window.
bool OpenMouse(HWND window) {
  if (mouse && window == mouseWindow) return true;
  if (!directInput && resolveDirectInput) {
    Attach(resolveDirectInput());
    resolveDirectInput = nullptr;
  }
  if (!directInput) return false;
  if (mouse) {
    mouse->Unacquire();
    mouse->Release();
    mouse = nullptr;
  }
  if (FAILED(directInput->CreateDevice(GUID_SysMouse, &mouse, nullptr))) return false;
  if (FAILED(mouse->SetDataFormat(&mouseFormat)) ||
      FAILED(mouse->SetCooperativeLevel(window, DISCL_NONEXCLUSIVE | DISCL_FOREGROUND))) {
    mouse->Release();
    mouse = nullptr;
    return false;
  }
  mouseWindow = window;
  return true;
}

void TakeMouse(float& dx, float& dy) {
  dx = dy = 0.0f;
  HWND window = GameWindow();
  if (!window || !OpenMouse(window)) return;
  DIMOUSESTATE state{};
  HRESULT result = mouse->GetDeviceState(sizeof(state), &state);
  if (result == DIERR_INPUTLOST || result == DIERR_NOTACQUIRED) {
    mouse->Acquire();
    return;
  }
  if (FAILED(result)) return;
  dx = static_cast<float>(state.lX);
  dy = static_cast<float>(state.lY);
}

constexpr UINT kRotateKey = 0x13;  // Scan code of R.
constexpr UINT kFastKey = 0x2A;    // Scan code of left Shift.
constexpr float kFast = 1.6f;  // Share of the normal freecam speed.
constexpr float kSlow = 0.4f;

bool KeyHeld(UINT scan) {
  return (GetAsyncKeyState(static_cast<int>(MapVirtualKeyA(scan, MAPVK_VSC_TO_VK))) & 0x8000) != 0;
}

float frameMouseX, frameMouseY;
int mouseOwner;

// Reads a pointer without crashing on a bad address.
bool ReadPointer(uintptr_t at, uintptr_t& out) {
  __try {
    out = *reinterpret_cast<const uintptr_t*>(at);
    return true;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    return false;
  }
}

uint8_t* Device(int player) { return DeviceForSlot(Slot(player)); }

bool IsPad(const uint8_t* device) { return device && device[game::kDeviceConnected]; }

// Returns the XInput slot of a device.
int XInputSlot(const uint8_t* device) {
  if (!IsPad(device)) return -1;
  using TypeFn = int(__fastcall*)(const void*);
  auto vtable = *reinterpret_cast<void* const* const*>(device);
  if (reinterpret_cast<TypeFn>(vtable[game::kDeviceTypeSlot])(device) != 1) return -1;
  return *reinterpret_cast<const int*>(device + game::kDeviceXInputSlot);
}

}  // namespace

// Looks up a player's device slot through the pad table.
int Slot(int player) {
  if (player < 0 || player > 1) return -1;
  auto character = reinterpret_cast<uintptr_t>(game::At<uint8_t*>(game::kPlayers + 8 * player));
  if (!character) return -1;
  uintptr_t pad;
  if (!ReadPointer(character + game::kCharacterPad, pad) || !pad) return -1;
  auto table = reinterpret_cast<uintptr_t>(game::At<uint8_t*>(game::kGamePads));
  if (!table || pad < table || pad >= table + game::kPadSize * game::kPadCount ||
      (pad - table) % game::kPadSize != 0)
    return -1;
  uintptr_t record;
  if (!ReadPointer(pad + game::kPadRecord, record) || !record) return -1;

  uintptr_t object = game::At<uintptr_t>(game::kGameObject);
  if (!object) return -1;
  int count = std::min(*reinterpret_cast<int*>(object + game::kGameRecordCount), 8);
  bool known = false;
  for (int i = 0; i < count && !known; ++i)
    known = *reinterpret_cast<uintptr_t*>(object + game::kGameRecords + 8 * i) == record;
  if (!known) return -1;

  int index = *reinterpret_cast<int*>(record + game::kRecordIndex);
  if (index < 0 || index >= 8) return -1;
  int slot = game::At<int>(game::kPadDirectMap) ? index : game::At<int>(game::kPadRemap + game::kPadRemapSize * index);
  return slot >= 0 && slot < 8 ? slot : -1;
}

uint8_t* DeviceForSlot(int slot) {
  if (slot < 0 || slot >= game::kPadSlots) return nullptr;
  uintptr_t manager = game::At<uintptr_t>(game::kDeviceManager);
  if (!manager) return nullptr;
  uintptr_t device = slot == 0 ? *reinterpret_cast<uintptr_t*>(manager + game::kDeviceDefault) : 0;
  if (!device) device = *reinterpret_cast<uintptr_t*>(manager + game::kDeviceList + 8 * slot);
  uintptr_t vtable;
  if (!device || !ReadPointer(device, vtable) || !game::InImage(vtable)) return nullptr;
  return reinterpret_cast<uint8_t*>(device);
}

namespace {

// Converts a device button index to an XInput button.
WORD ButtonMask(int code) {
  switch (code) {
    case 0: return XINPUT_GAMEPAD_A;
    case 1: return XINPUT_GAMEPAD_B;
    case 2: return XINPUT_GAMEPAD_X;
    case 3: return XINPUT_GAMEPAD_Y;
    case 8: return XINPUT_GAMEPAD_DPAD_LEFT;
    case 9: return XINPUT_GAMEPAD_DPAD_RIGHT;
    case 10: return XINPUT_GAMEPAD_DPAD_UP;
    case 11: return XINPUT_GAMEPAD_DPAD_DOWN;
    case 12: return XINPUT_GAMEPAD_START;
    case 13: return XINPUT_GAMEPAD_BACK;
    case 14: return XINPUT_GAMEPAD_LEFT_SHOULDER;
    case 15: return XINPUT_GAMEPAD_RIGHT_SHOULDER;
    case 18: return XINPUT_GAMEPAD_LEFT_THUMB;
    case 19: return XINPUT_GAMEPAD_RIGHT_THUMB;
  }
  return 0;
}

// Finds the device slot of an XInput pad.
int PadSlot(int pad) {
  for (int slot = 0; slot < game::kPadSlots; ++slot)
    if (XInputSlot(DeviceForSlot(slot)) == pad) return slot;
  return -1;
}

// Returns the keyboard slot of a player.
int KeyboardSlot(int player) {
  int slot = Slot(player);
  return slot >= game::kPadSlots ? slot : game::kPadSlots + 2 * player;
}

void Deadzone(float& x, float& y, float deadzone) {
  float length = std::sqrt(x * x + y * y);
  if (length <= deadzone) {
    x = y = 0.0f;
    return;
  }
  float scale = std::fmin((length - deadzone) / (1.0f - deadzone), 1.0f) / length;
  x *= scale;
  y *= scale;
}

// Finds the last used pad that belongs to no player.
int SparePad(XINPUT_STATE& out, int skipA, int skipB) {
  static DWORD active = XUSER_MAX_COUNT;
  static DWORD packets[XUSER_MAX_COUNT];
  static bool connected[XUSER_MAX_COUNT];
  static DWORD lastScan;
  DWORD now = GetTickCount();
  bool scanEmpty = now - lastScan >= 1000;
  if (scanEmpty) lastScan = now;
  for (DWORD i = 0; i < XUSER_MAX_COUNT; ++i) {
    if (static_cast<int>(i) == skipA || static_cast<int>(i) == skipB) {
      if (active == i) active = XUSER_MAX_COUNT;
      continue;
    }
    if (!connected[i] && !scanEmpty) continue;
    XINPUT_STATE state{};
    connected[i] = XInputGetState(i, &state) == ERROR_SUCCESS;
    if (!connected[i]) {
      if (active == i) active = XUSER_MAX_COUNT;
      continue;
    }
    if (active == XUSER_MAX_COUNT) active = i;
    if (state.dwPacketNumber == packets[i]) continue;
    packets[i] = state.dwPacketNumber;
    const XINPUT_GAMEPAD& g = state.Gamepad;
    bool busy = g.wButtons || g.bLeftTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD ||
                g.bRightTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD ||
                abs(g.sThumbLX) > XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE ||
                abs(g.sThumbLY) > XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE ||
                abs(g.sThumbRX) > XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE ||
                abs(g.sThumbRY) > XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE;
    if (busy) active = i;
  }
  if (active == XUSER_MAX_COUNT || XInputGetState(active, &out) != ERROR_SUCCESS) return -1;
  return static_cast<int>(active);
}

}  // namespace

void Install(HMODULE game) {
  hook::Import(game, "user32.dll", "PeekMessageW", OnPeekMessage, gamePeekMessage);
  hook::Import(game, "user32.dll", "ClipCursor", OnClipCursor, gameClipCursor);
  if (!gameClipCursor) gameClipCursor = ClipCursor;
  uintptr_t base = game::Base();
  hook::Call(base + game::kDoorMenuResetCall, base + game::kMenuReset, reinterpret_cast<void*>(OnDoorMenuReset));
}

void SetDirectInput(void* (*resolve)()) { resolveDirectInput = resolve; }

HWND GameWindow() {
  HWND front = GetForegroundWindow();
  DWORD pid = 0;
  if (!front || (GetWindowThreadProcessId(front, &pid), pid != GetCurrentProcessId())) return nullptr;
  return front;
}

bool MenuOpen() {
  uintptr_t manager = game::At<uintptr_t>(game::kInputManager);
  return manager && *reinterpret_cast<const uint8_t*>(manager + game::kInputMenuMode) != 0;
}

void BeginFrame() {
  TakeMouse(frameMouseX, frameMouseY);
  // Keeps leftover mouse look from deselecting a new menu's option.
  if (MenuOpen() && GetTickCount() - lastCapture < kMenuSettle) {
    float& idle = *reinterpret_cast<float*>(game::At<uintptr_t>(game::kInputManager) + game::kInputMouseIdle);
    idle = std::max(idle, kMouseStill);
    game::At<uint8_t>(game::kMenuSelected) = 1;
  }
  // The game skips this update while a door menu closes.
  menuWasSelected = game::At<uint8_t>(game::kMenuSelected) != 0;
  game::At<uint8_t>(game::kMenuWasSelected) = menuWasSelected;
  // Gives player 2 the mouse when only player 1 is on a pad.
  bool second = game::At<uint8_t*>(game::kPlayers + 8) != nullptr;
  mouseOwner = second && IsPad(Device(0)) && !IsPad(Device(1)) ? 1 : 0;
}

void Look(int player, float& stickX, float& stickY, float& mouseX, float& mouseY) {
  stickX = stickY = mouseX = mouseY = 0.0f;
  auto device = Device(player);
  if (IsPad(device)) {
    stickX = *reinterpret_cast<const float*>(device + game::kDeviceRightX);
    stickY = *reinterpret_cast<const float*>(device + game::kDeviceRightY);
    Deadzone(stickX, stickY, XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE / 32767.0f);
  }
  if (player == 0) {
    XINPUT_STATE state{};
    if (SparePad(state, XInputSlot(Device(0)), XInputSlot(Device(1))) >= 0) {
      float x = state.Gamepad.sThumbRX / 32767.0f, y = state.Gamepad.sThumbRY / 32767.0f;
      Deadzone(x, y, XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE / 32767.0f);
      stickX += x;
      stickY += y;
    }
  }
  if (player == mouseOwner) {
    mouseX = frameMouseX;
    mouseY = frameMouseY;
  }
}

bool RotateHeld(int player) {
  if (player != mouseOwner || !GameWindow()) return false;
  return KeyHeld(kRotateKey);
}

uint32_t Slots(int player) {
  int slot = Slot(player), other = Slot(1 - player);
  uint32_t slots = slot >= 0 ? 1u << slot : 0;
  int keyboard = KeyboardSlot(player);
  if (player == mouseOwner && keyboard != other) slots |= 1u << keyboard;
  return slots;
}

void Fly(int player, float& right, float& up, float& forward) {
  right = up = forward = 0.0f;
  if (!GameWindow()) return;
  bool fast = player == mouseOwner && KeyHeld(kFastKey), slow = false;
  uint32_t slots = Slots(player);
  for (int slot = 0; slot < keybinds::kSlots; ++slot) {
    if (!(slots >> slot & 1)) continue;
    keybinds::Buttons read = keybinds::Read(slot);
    auto pressed = [&](uint32_t button) { return (read.held & button) != 0 ? 1.0f : 0.0f; };
    Deadzone(read.x, read.y, XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE / 32767.0f);
    right += read.x + pressed(game::kButtonRight) - pressed(game::kButtonLeft);
    forward += read.y + pressed(game::kButtonUp) - pressed(game::kButtonDown);
    up += pressed(game::kButtonNextSpell) - pressed(game::kButtonPreviousSpell);
    if (slot >= game::kPadSlots) fast |= (read.held & game::kButtonJump) != 0;
    auto device = DeviceForSlot(slot);
    if (!IsPad(device)) continue;
    constexpr float kPulled = XINPUT_GAMEPAD_TRIGGER_THRESHOLD / 255.0f;
    fast |= *reinterpret_cast<const float*>(device + game::kDeviceRightTrigger) > kPulled;
    slow |= *reinterpret_cast<const float*>(device + game::kDeviceLeftTrigger) > kPulled;
  }
  float speed = fast == slow ? 1.0f : fast ? kFast : kSlow;
  for (float* axis : {&right, &up, &forward}) *axis = std::clamp(*axis, -1.0f, 1.0f) * speed;
}

bool Pressed(keybinds::Action action, int player) {
  if (player < 0 || player > 1) return false;
  bool down = false;
  if (GameWindow()) {
    int slot = Slot(player);
    if (keybinds::Down(action, slot, DeviceForSlot(slot))) down = true;
    if (player == mouseOwner) {
      int key = keybinds::Key(action, KeyboardSlot(player));
      if (key && (GetAsyncKeyState(key) & 0x8000)) down = true;
    }
    if (player == 0) {
      XINPUT_STATE state{};
      int pad = SparePad(state, XInputSlot(Device(0)), XInputSlot(Device(1)));
      if (pad >= 0) {
        int spare = PadSlot(pad);
        WORD button = ButtonMask(keybinds::Button(action, spare));
        auto device = DeviceForSlot(spare);
        if (button ? (state.Gamepad.wButtons & button) != 0 : keybinds::Down(action, spare, device)) down = true;
      }
    }
  }
  bool pressed = down && !held[action][player];
  held[action][player] = down;
  return pressed;
}

void Capture(bool on) {
  if (on) lastCapture = GetTickCount();
  wantCapture = on;
}

void Gameplay() { lastGameplay = GetTickCount(); }

}  // namespace input
