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

int toggleKey;
WORD togglePad;
bool toggleHeld[2];

// The cursor is updated from the game's message loop.
using PeekMessageFn = BOOL(WINAPI*)(LPMSG, HWND, UINT, UINT, UINT);
using ClipCursorFn = BOOL(WINAPI*)(const RECT*);
PeekMessageFn gamePeekMessage;
ClipCursorFn gameClipCursor;
volatile bool wantCapture;            // Set by the game thread during mouse look.
volatile DWORD lastGameplay;          // Time of the last frame of play.
constexpr DWORD kGameplayHold = 150;  // Milliseconds before the cursor returns.
bool hidden;                          // Set while the cursor is hidden.
bool captured;
DWORD lastClip;

BOOL WINAPI OnPeekMessage(LPMSG msg, HWND window, UINT first, UINT last, UINT remove) {
  DWORD now = GetTickCount();
  bool on = wantCapture;
  bool hide = on || (lastGameplay && now - lastGameplay < kGameplayHold && GameWindow());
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
    HWND front = GetForegroundWindow();
    RECT r;
    if (front && GetClientRect(front, &r)) {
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

// Maps an XInput button to its index in a device object.
int ButtonCode(WORD mask) {
  switch (mask) {
    case XINPUT_GAMEPAD_A: return 0;
    case XINPUT_GAMEPAD_B: return 1;
    case XINPUT_GAMEPAD_X: return 2;
    case XINPUT_GAMEPAD_Y: return 3;
    case XINPUT_GAMEPAD_DPAD_LEFT: return 8;
    case XINPUT_GAMEPAD_DPAD_RIGHT: return 9;
    case XINPUT_GAMEPAD_DPAD_UP: return 10;
    case XINPUT_GAMEPAD_DPAD_DOWN: return 11;
    case XINPUT_GAMEPAD_START: return 12;
    case XINPUT_GAMEPAD_BACK: return 13;
    case XINPUT_GAMEPAD_LEFT_SHOULDER: return 14;
    case XINPUT_GAMEPAD_RIGHT_SHOULDER: return 15;
    case XINPUT_GAMEPAD_LEFT_THUMB: return 18;
    case XINPUT_GAMEPAD_RIGHT_THUMB: return 19;
  }
  return -1;
}

namespace {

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
bool SparePad(XINPUT_STATE& out, int skipA, int skipB) {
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
  if (active == XUSER_MAX_COUNT) return false;
  return XInputGetState(active, &out) == ERROR_SUCCESS;
}

}  // namespace

void Install(HMODULE game, int key, WORD pad) {
  toggleKey = key;
  togglePad = pad;
  hook::Import(game, "user32.dll", "PeekMessageW", OnPeekMessage, gamePeekMessage);
  hook::Import(game, "user32.dll", "ClipCursor", OnClipCursor, gameClipCursor);
  if (!gameClipCursor) gameClipCursor = ClipCursor;
}

void SetDirectInput(void* (*resolve)()) { resolveDirectInput = resolve; }

HWND GameWindow() {
  HWND front = GetForegroundWindow();
  DWORD pid = 0;
  if (!front || (GetWindowThreadProcessId(front, &pid), pid != GetCurrentProcessId())) return nullptr;
  return front;
}

void BeginFrame() {
  TakeMouse(frameMouseX, frameMouseY);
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
    if (SparePad(state, XInputSlot(Device(0)), XInputSlot(Device(1)))) {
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

bool TogglePressed(int player) {
  if (player < 0 || player > 1) return false;
  bool down = false;
  if (GameWindow()) {
    int slot = Slot(player);
    if (keybinds::Down(slot, DeviceForSlot(slot))) down = true;
    if (player == mouseOwner && toggleKey && (GetAsyncKeyState(toggleKey) & 0x8000)) down = true;
    if (player == 0 && togglePad) {
      XINPUT_STATE state{};
      if (SparePad(state, XInputSlot(Device(0)), XInputSlot(Device(1))) &&
          (state.Gamepad.wButtons & togglePad) == togglePad)
        down = true;
    }
  }
  bool pressed = down && !toggleHeld[player];
  toggleHeld[player] = down;
  return pressed;
}

void Capture(bool on) { wantCapture = on && GameWindow() != nullptr; }

void Gameplay() { lastGameplay = GetTickCount(); }

}  // namespace input
