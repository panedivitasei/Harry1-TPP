#include <windows.h>
#include <unknwn.h>
#include <xinput.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <string>

#include "atlas.h"
#include "game.h"
#include "input.h"
#include "keybinds.h"
#include "orbit_camera.h"

namespace {

std::string iniPath;

int Setting(const char* section, const char* key, int fallback) {
  return GetPrivateProfileIntA(section, key, fallback, iniPath.c_str());
}

std::string Text(const char* section, const char* key, const char* fallback) {
  char value[256];
  GetPrivateProfileStringA(section, key, fallback, value, sizeof(value), iniPath.c_str());
  return value;
}

// Converts a key name from the ini to a virtual-key code.
int KeyCode(const std::string& name) {
  if (name.empty()) return 0;
  if ((name[0] == 'F' || name[0] == 'f') && name.size() > 1 && isdigit(static_cast<unsigned char>(name[1]))) {
    int n = atoi(name.c_str() + 1);
    if (n >= 1 && n <= 24) return VK_F1 + n - 1;
  }
  if (name.size() == 1 && isalnum(static_cast<unsigned char>(name[0])))
    return toupper(static_cast<unsigned char>(name[0]));
  return atoi(name.c_str());
}

WORD PadButton(const std::string& name) {
  static const struct {
    const char* name;
    WORD mask;
  } buttons[] = {{"A", XINPUT_GAMEPAD_A},
                 {"B", XINPUT_GAMEPAD_B},
                 {"X", XINPUT_GAMEPAD_X},
                 {"Y", XINPUT_GAMEPAD_Y},
                 {"LB", XINPUT_GAMEPAD_LEFT_SHOULDER},
                 {"RB", XINPUT_GAMEPAD_RIGHT_SHOULDER},
                 {"Back", XINPUT_GAMEPAD_BACK},
                 {"Start", XINPUT_GAMEPAD_START},
                 {"LeftThumb", XINPUT_GAMEPAD_LEFT_THUMB},
                 {"RightThumb", XINPUT_GAMEPAD_RIGHT_THUMB},
                 {"DpadUp", XINPUT_GAMEPAD_DPAD_UP},
                 {"DpadDown", XINPUT_GAMEPAD_DPAD_DOWN},
                 {"DpadLeft", XINPUT_GAMEPAD_DPAD_LEFT},
                 {"DpadRight", XINPUT_GAMEPAD_DPAD_RIGHT}};
  for (const auto& b : buttons)
    if (_stricmp(name.c_str(), b.name) == 0) return b.mask;
  return 0;
}

FARPROC SystemDirectInput() {
  char path[MAX_PATH];
  if (!GetSystemDirectoryA(path, MAX_PATH)) return nullptr;
  strcat_s(path, "\\dinput8.dll");
  HMODULE system = LoadLibraryA(path);
  return system ? GetProcAddress(system, "DirectInput8Create") : nullptr;
}

orbit::Settings ReadSettings() {
  orbit::Settings s;
  s.orbit = Setting("Camera", "Orbit", 1) != 0;
  s.startEnabled = Setting("Camera", "StartEnabled", 0) != 0;
  s.distance = std::clamp(static_cast<float>(atof(Text("Camera", "Distance", "2.5").c_str())), 0.5f, 10.0f);
  s.collision = Setting("Camera", "Collision", 1) != 0;
  s.mouseLook = Setting("Camera", "MouseLook", 1) != 0;
  s.hideCursor = Setting("Controls", "HideCursor", 1) != 0;
  s.mouseSensitivity = std::clamp(Setting("Camera", "MouseSensitivity", 100), 10, 500) / 100.0f;
  s.gamepadSensitivity = std::clamp(Setting("Camera", "GamepadSensitivity", 100), 10, 500) / 100.0f;
  s.invertY = Setting("Camera", "InvertMouse", 0) != 0;
  s.ease = std::clamp(Setting("Camera", "Ease", 60), 0, 300) / 100.0f;
  s.skipCutscenes = Setting("Gameplay", "SkipCutscenes", 1) != 0;
  s.depthOfField = Setting("Graphics", "DepthOfField", 0) != 0;
  s.alwaysSplit = Setting("Camera", "AlwaysSplit", 1) != 0;
  std::string split = Text("Camera", "SplitScreen", "Vertical");
  s.splitMode = _stricmp(split.c_str(), "Horizontal") == 0 ? 2 : _stricmp(split.c_str(), "Dynamic") == 0 ? 0 : 1;
  s.keepSplit = Setting("Camera", "KeepSplit", 1) != 0;
  return s;
}

FILETIME IniWriteTime() {
  WIN32_FILE_ATTRIBUTE_DATA data{};
  GetFileAttributesExA(iniPath.c_str(), GetFileExInfoStandard, &data);
  return data.ftLastWriteTime;
}

// Reloads the ini after it changes.
void PollIni() {
  static FILETIME seen = IniWriteTime();
  static int frames;
  if (++frames % 60) return;
  FILETIME now = IniWriteTime();
  if (CompareFileTime(&now, &seen) == 0) return;
  seen = now;
  orbit::Reload(ReadSettings());
}

void Install() {
  if (!game::Supported()) return;
  atlas::Install();
  int toggleKey = KeyCode(Text("Controls", "ToggleKey", "F1"));
  WORD togglePad = PadButton(Text("Controls", "TogglePad", "LeftThumb"));
  input::Install(GetModuleHandleW(nullptr), toggleKey, togglePad);
  input::SetDirectInput([]() -> void* { return reinterpret_cast<void*>(SystemDirectInput()); });
  int scancode = toggleKey ? static_cast<int>(MapVirtualKeyA(toggleKey, MAPVK_VK_TO_VSC)) : 0;
  int padCode = togglePad ? input::ButtonCode(togglePad) : -1;
  keybinds::Install(iniPath, scancode, padCode);

  orbit::Settings s = ReadSettings();
  if (s.orbit || s.skipCutscenes) orbit::Install(s, PollIni);
}

}  // namespace

extern "C" HRESULT WINAPI DirectInput8Create(HINSTANCE instance, DWORD version, REFIID riid, LPVOID* out,
                                             LPUNKNOWN outer) {
  static const auto real = reinterpret_cast<decltype(&DirectInput8Create)>(SystemDirectInput());
  return real ? real(instance, version, riid, out, outer) : E_FAIL;
}

BOOL WINAPI DllMain(HINSTANCE self, DWORD reason, LPVOID) {
  if (reason != DLL_PROCESS_ATTACH) return TRUE;
  DisableThreadLibraryCalls(self);

  iniPath.assign(MAX_PATH, '\0');
  iniPath.resize(GetModuleFileNameA(self, iniPath.data(), MAX_PATH));
  iniPath = iniPath.substr(0, iniPath.find_last_of('\\') + 1) + "LegoHarry1.ini";

  // Installs the hooks before the game starts running.
  Install();
  return TRUE;
}
