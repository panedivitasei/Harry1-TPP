#include <windows.h>
#include <unknwn.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <string>

#include "atlas.h"
#include "game.h"
#include "input.h"
#include "keybinds.h"
#include "options.h"
#include "orbit_camera.h"

namespace {

std::string iniPath, bindingsPath;

int Setting(const char* section, const char* key, int fallback) {
  return GetPrivateProfileIntA(section, key, fallback, iniPath.c_str());
}

std::string Text(const char* section, const char* key, const char* fallback) {
  char value[256];
  GetPrivateProfileStringA(section, key, fallback, value, sizeof(value), iniPath.c_str());
  return value;
}

// Saves a setting to the ini.
void SaveSetting(const char* section, const char* key, int value) {
  WritePrivateProfileStringA(section, key, std::to_string(value).c_str(), iniPath.c_str());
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
  s.startEnabled = Setting("Camera", "StartEnabled", 1) != 0;
  s.distance = std::clamp(static_cast<float>(atof(Text("Camera", "Distance", "2.5").c_str())), 0.5f, 10.0f);
  s.collision = Setting("Camera", "Collision", 1) != 0;
  s.mouseLook = Setting("Camera", "MouseLook", 1) != 0;
  s.hideCursor = Setting("Controls", "HideCursor", 1) != 0;
  s.mouseSensitivity = std::clamp(Setting("Camera", "MouseSensitivity", 100), 10, 500) / 100.0f;
  s.gamepadSensitivity = std::clamp(Setting("Camera", "GamepadSensitivity", 100), 10, 500) / 100.0f;
  s.leviosaSensitivity = std::clamp(Setting("Leviosa", "Sensitivity", 50), 10, 500) / 100.0f;
  s.leviosaWeight = std::clamp(Setting("Leviosa", "Weight", 50), 0, 200) / 100.0f;
  s.leviosaCollision = Setting("Leviosa", "Collision", 1) != 0;
  s.invertY = Setting("Camera", "InvertMouse", 0) != 0;
  s.ease = std::clamp(Setting("Camera", "Ease", 60), 0, 300) / 100.0f;
  s.skipCutscenes = Setting("Gameplay", "SkipCutscenes", 1) != 0;
  s.depthOfField = Setting("Graphics", "DepthOfField", 0) != 0;
  s.alwaysSplit = Setting("Camera", "AlwaysSplit", 1) != 0;
  std::string split = Text("Camera", "SplitScreen", "Vertical");
  s.splitMode = _stricmp(split.c_str(), "Horizontal") == 0 ? 2 : _stricmp(split.c_str(), "Dynamic") == 0 ? 0 : 1;
  s.keepSplit = Setting("Camera", "KeepSplit", 1) != 0;
  s.splitFreecam = Setting("Camera", "SplitScreenFreecam", 0) != 0;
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
  input::Install(GetModuleHandleW(nullptr));
  input::SetDirectInput([]() -> void* { return reinterpret_cast<void*>(SystemDirectInput()); });
  keybinds::Install(bindingsPath);

  orbit::Settings s = ReadSettings();
  if (s.orbit || s.skipCutscenes) orbit::Install(s, PollIni);
  if (s.orbit) options::Install(SaveSetting);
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

  std::string path(MAX_PATH, '\0');
  path.resize(GetModuleFileNameA(self, path.data(), MAX_PATH));
  path = path.substr(0, path.find_last_of('\\') + 1) + "LegoHarry1";
  iniPath = path + ".ini";
  bindingsPath = path + ".bindings";

  // Installs the hooks before the game starts running.
  Install();
  return TRUE;
}
