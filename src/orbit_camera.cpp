#include "orbit_camera.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "cutscene.h"
#include "game.h"
#include "hook.h"
#include "input.h"

namespace orbit {
namespace {

using UpdateFn = int64_t(__fastcall*)(uint8_t index);
using SplitUpdateFn = void(__fastcall*)(uint8_t* camera, uint8_t* character, uint8_t* main, uint8_t* camA);
using SplitDistanceFn = void(__fastcall*)(uint8_t* viewports, float* dt, void* players);
using NuCameraSetFn = void(__fastcall*)(void* context, float* camera, int64_t);
using RayTestFn = int(__fastcall*)(float* start, float* ray, float radius, float unused, int a5, int16_t flags,
                                   uint16_t mask);
using SplitScreenFn = char(__fastcall*)(void* viewports);
using FocusFn = char(__fastcall*)(int64_t cutscene, int64_t out);
using CoopModeFn = int64_t(__fastcall*)(uint8_t* viewports, int mode, int players);

constexpr float kPi = 3.14159265f;
constexpr float kTargetHeight = 0.4f;  // Height of a minifigure's middle.
constexpr float kYawSpeed = 3.0f;      // Radians per second at full stick.
constexpr float kPitchSpeed = 2.0f;
constexpr float kMinPitch = -0.35f;
constexpr float kMaxPitch = 1.2f;
constexpr float kRadiansPerCount = 0.0025f;  // Radians per mouse count.
constexpr float kFarApart = 10.0f;           // Distance that keeps a dynamic split open.

constexpr float kWallMargin = 0.25f;  // Gap kept in front of a wall.
constexpr float kMinDistance = 0.4f;
constexpr float kPullInRate = 0.75f;  // Speed of moving in toward the character.
constexpr float kInsideRate = 3.0f;   // Speed of moving in from behind a wall.
constexpr float kPushOutRate = 1.0f;  // Speed of moving back out.
constexpr float kSurfaceMargin = 0.05f;

Settings settings;
void (*tick)();  // Called once per frame.
float frameDt;
bool mouseWanted;  // Set when an orbit uses the mouse.

// Blend state of an orbit on one game camera.
struct View {
  uint8_t* camera = nullptr;
  float blend = 0.0f;          // Goes from 0 for the game's camera to 1 for the orbit.
  float clearDistance = 0.0f;  // Distance allowed by collision.
};
struct Orbit {
  bool enabled = false;  // Switched by the camera toggle.
  bool active = false;   // Set once the orbit has its starting angles.
  float yaw = 0.0f, pitch = 0.0f;
  View views[2];  // Main and split-screen views.
};
Orbit orbits[2];

float FrameSeconds() {
  static LARGE_INTEGER lastTick;
  LARGE_INTEGER now, freq;
  QueryPerformanceCounter(&now);
  QueryPerformanceFrequency(&freq);
  float dt = lastTick.QuadPart ? float(now.QuadPart - lastTick.QuadPart) / float(freq.QuadPart) : 0.0f;
  lastTick = now;
  return std::min(dt, 0.1f);
}

uint8_t* Viewports() {
  uintptr_t object = game::At<uintptr_t>(game::kGameObject);
  return object ? reinterpret_cast<uint8_t*>(object + game::kViewports) : nullptr;
}

bool SplitScreen() {
  auto viewports = Viewports();
  return viewports && reinterpret_cast<SplitScreenFn>(game::Base() + game::kSplitScreen)(viewports) != 0;
}

// Checks whether a person controls the character.
bool Human(int player) {
  auto character = game::At<uint8_t*>(game::kPlayers + 8 * player);
  return character && (*reinterpret_cast<uint32_t*>(character + game::kCharacterFlags) & 0x200) != 0;
}

// Picks the player shown on the main camera.
int MainPlayer() { return Human(1) && !Human(0) ? 1 : 0; }

// Decides whether the split must stay on.
bool KeepSplit() { return settings.keepSplit && Human(0) && Human(1) && !cutscene::Playing(); }

// Checks for the bulletin board in the hub.
bool ViewingBoard() {
  auto world = game::At<const uint8_t*>(game::kWorld);
  auto shop = world ? *reinterpret_cast<const uint8_t* const*>(world + game::kWorldShop) : nullptr;
  if (!shop) return false;
  auto current = *reinterpret_cast<const uintptr_t*>(shop + game::kShopCurrent);
  return current && current == *reinterpret_cast<const uintptr_t*>(shop + game::kShopLevelSelect);
}

// Checks whether the game is framing a hub display.
bool ViewingDisplay(const uint8_t* camera) {
  return camera[game::kCameraMode] == game::kCameraModeDisplay || ViewingBoard();
}

// Pulls the camera in front of walls.
void KeepOutOfWalls(View& view, const float* from, float* p) {
  float ray[3] = {p[0] - from[0], p[1] - from[1], p[2] - from[2]};
  float wanted = std::sqrt(ray[0] * ray[0] + ray[1] * ray[1] + ray[2] * ray[2]);
  float allowed = wanted, surface = wanted;
  float start[3] = {from[0], from[1], from[2]};
  float probe[3] = {ray[0], ray[1], ray[2]};
  if (reinterpret_cast<RayTestFn>(game::Base() + game::kRayTest)(start, probe, 0.0f, 1.0f, 0, 0, 0xFFFF)) {
    float hit = std::sqrt(probe[0] * probe[0] + probe[1] * probe[1] + probe[2] * probe[2]);
    allowed = std::clamp(hit - kWallMargin, kMinDistance, wanted);
    surface = std::max(hit - kSurfaceMargin, kMinDistance);
  }
  float rate = allowed >= view.clearDistance ? kPushOutRate : view.clearDistance > surface ? kInsideRate : kPullInRate;
  view.clearDistance += (allowed - view.clearDistance) * std::min(rate * frameDt, 1.0f);
  float scale = wanted > 1e-4f ? view.clearDistance / wanted : 0.0f;
  for (int i = 0; i < 3; ++i) p[i] = from[i] + ray[i] * scale;
}

void BuildMatrix(const Orbit& orbit, View& view, const float* target, float* m) {
  float yaw = orbit.yaw, pitch = orbit.pitch;
  const float f[3] = {std::sin(yaw) * std::cos(pitch), -std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
  const float r[3] = {std::cos(yaw), 0.0f, -std::sin(yaw)};
  const float u[3] = {f[1] * r[2], f[2] * r[0] - f[0] * r[2], -f[1] * r[0]};
  const float from[3] = {target[0], target[1] + kTargetHeight, target[2]};
  float p[3] = {from[0] - f[0] * settings.distance, from[1] - f[1] * settings.distance,
                from[2] - f[2] * settings.distance};
  if (settings.collision) KeepOutOfWalls(view, from, p);
  const float rows[16] = {r[0], r[1], r[2], 0, u[0], u[1], u[2], 0, f[0], f[1], f[2], 0, p[0], p[1], p[2], 1};
  memcpy(m, rows, sizeof(rows));
}

void Normalize(float* v) {
  float size = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
  if (size > 1e-6f)
    for (int i = 0; i < 3; ++i) v[i] /= size;
}

void Cross(const float* a, const float* b, float* out) {
  out[0] = a[1] * b[2] - a[2] * b[1];
  out[1] = a[2] * b[0] - a[0] * b[2];
  out[2] = a[0] * b[1] - a[1] * b[0];
}

// Blends two camera matrices.
void BlendCamera(const float* a, const float* b, float t, float* out) {
  float f[3], u[3], p[3], r[3];
  for (int i = 0; i < 3; ++i) {
    f[i] = a[8 + i] + (b[8 + i] - a[8 + i]) * t;
    u[i] = a[4 + i] + (b[4 + i] - a[4 + i]) * t;
    p[i] = a[12 + i] + (b[12 + i] - a[12 + i]) * t;
  }
  Normalize(f);
  float along = u[0] * f[0] + u[1] * f[1] + u[2] * f[2];
  for (int i = 0; i < 3; ++i) u[i] -= f[i] * along;
  if (u[0] * u[0] + u[1] * u[1] + u[2] * u[2] < 1e-8f) {  // Uses world up when forward and up are parallel.
    u[0] = -f[0] * f[1];
    u[1] = 1.0f - f[1] * f[1];
    u[2] = -f[2] * f[1];
  }
  Normalize(u);
  Cross(u, f, r);  // Rebuilds the right axis.
  Normalize(r);
  Cross(f, r, u);
  const float rows[16] = {r[0], r[1], r[2], 0, u[0], u[1], u[2], 0, f[0], f[1], f[2], 0, p[0], p[1], p[2], 1};
  memcpy(out, rows, sizeof(rows));
}

// Blends a player's orbit onto a game camera.
bool Drive(int player, int role, uint8_t* camera, uint8_t* character, bool want, bool release) {
  Orbit& orbit = orbits[player];
  View& view = orbit.views[role];
  if (camera != view.camera) {  // Restarts the blend on a new camera.
    view.camera = camera;
    view.blend = 0.0f;
  }
  float step = frameDt / std::max(settings.ease, 0.01f);
  if (!want && release) view.blend = 0.0f;  // Skips the blend for a cutscene.
  view.blend = std::clamp(view.blend + (want ? step : -step), 0.0f, 1.0f);
  if (view.blend <= 0.0f || !camera || !character) {
    view.clearDistance = 0.0f;
    const View& other = orbit.views[1 - role];
    if (!want && other.blend <= 0.0f) orbit.active = false;
    return false;
  }

  auto matrix = reinterpret_cast<float*>(camera + game::kCameraMatrix);
  if (!orbit.active) {  // Starts from the game camera's angles.
    orbit.yaw = std::atan2(matrix[8], matrix[10]);
    orbit.pitch = std::clamp(std::asin(std::clamp(-matrix[9], -1.0f, 1.0f)), kMinPitch, kMaxPitch);
    orbit.active = true;
  }
  if (view.clearDistance <= 0.0f) view.clearDistance = settings.distance;

  if (want && !input::MenuOpen()) {
    float x, y, mouseX, mouseY;
    input::Look(player, x, y, mouseX, mouseY);
    float counts = settings.mouseLook ? kRadiansPerCount * settings.mouseSensitivity : 0.0f;
    if (settings.mouseLook && (mouseX != 0.0f || mouseY != 0.0f || player == 0)) mouseWanted = true;
    orbit.yaw += x * kYawSpeed * settings.gamepadSensitivity * frameDt + mouseX * counts;
    orbit.pitch += -y * kPitchSpeed * settings.gamepadSensitivity * frameDt +
                   mouseY * counts * (settings.invertY ? -1.0f : 1.0f);
    orbit.pitch = std::clamp(orbit.pitch, kMinPitch, kMaxPitch);
    orbit.yaw = std::remainder(orbit.yaw, 2.0f * kPi);
  }

  auto position = reinterpret_cast<const float*>(character + game::kCharacterPosition);
  float orbitMatrix[16];
  BuildMatrix(orbit, view, position, orbitMatrix);
  float t = view.blend * view.blend * (3.0f - 2.0f * view.blend);  // Smoothstep.
  if (t < 1.0f) {                                                  // Leaves the game's camera state alone during a blend.
    BlendCamera(matrix, orbitMatrix, t, matrix);
    return true;
  }
  memcpy(matrix, orbitMatrix, sizeof(orbitMatrix));

  // Copies the orbit into the game's camera state.
  memcpy(camera + game::kCameraPosition, matrix + 12, 3 * sizeof(float));
  auto target = reinterpret_cast<float*>(camera + game::kCameraTarget);
  target[0] = position[0];
  target[1] = position[1] + kTargetHeight;
  target[2] = position[2];
  *reinterpret_cast<uint32_t*>(camera + game::kCameraYaw) =
      static_cast<uint32_t>(std::lround(orbit.yaw * 32768.0f / kPi)) & 0xFFFF;
  return true;
}

bool broken;  // Set after a crash is caught in the mod's own code.

// Runs `fn` with crashes caught.
template <class Fn>
void Guarded(Fn fn) {
  __try {
    fn();
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    broken = true;
  }
}

// Updates the orbit on the main camera.
void UpdateFrame() {
  if (settings.skipCutscenes) cutscene::AllowSkip();
  if (!settings.depthOfField) game::At<int>(game::kDofDisable) = 2;
  frameDt = FrameSeconds();
  int main = MainPlayer();
  auto camera = game::At<uint8_t*>(game::kMainCamera);
  auto character = game::At<uint8_t*>(game::kPlayers + 8 * main);
  if (!character || !camera) {
    input::Capture(false);
    mouseWanted = false;
    return;
  }
  input::BeginFrame();
  input::Capture(settings.mouseLook && mouseWanted);
  if (settings.hideCursor && !input::MenuOpen()) input::Gameplay();
  mouseWanted = false;
  for (int player = 0; player < 2; ++player)
    if (input::TogglePressed(player)) orbits[player].enabled = !orbits[player].enabled;

  bool cut = cutscene::Playing();
  // Turns the split back on for a second player.
  auto viewports = Viewports();
  if (viewports && KeepSplit() && *reinterpret_cast<int*>(viewports + game::kViewportMode) == 3)
    reinterpret_cast<CoopModeFn>(game::Base() + game::kCoopMode)(viewports, 2, game::At<int>(game::kPlayerCount));

  Orbit& idle = orbits[1 - main];  // Only one orbit shows on the main camera.
  idle.views[0].blend = 0.0f;
  if (idle.views[1].blend <= 0.0f) idle.active = false;
  // Two players on one screen keep the game's camera.
  bool want = settings.orbit && orbits[main].enabled && !cut && !ViewingDisplay(camera) && !SplitScreen() &&
              !(Human(0) && Human(1));
  if (!Drive(main, 0, camera, character, want, cut)) return;

  auto nuCamera = game::At<float*>(game::kNuCamera);
  if (nuCamera) {
    memcpy(nuCamera, camera + game::kCameraMatrix, 16 * sizeof(float));
    reinterpret_cast<NuCameraSetFn>(game::Base() + game::kNuCameraSet)(
        reinterpret_cast<void*>(game::Base() + game::kNuCameraContext), nuCamera, 0);
  }
}

// Runs with the game's main camera update.
int64_t __fastcall OnUpdate(uint8_t index) {
  int64_t result = reinterpret_cast<UpdateFn>(game::Base() + game::kCameraUpdate)(index);
  if (!broken)
    Guarded([] {
      if (tick) tick();
      UpdateFrame();
    });
  return result;
}

// Runs with the game's split-screen camera update.
void __fastcall OnSplitUpdate(uint8_t* camera, uint8_t* character, uint8_t* main, uint8_t* camA) {
  reinterpret_cast<SplitUpdateFn>(game::Base() + game::kSplitUpdate)(camera, character, main, camA);
  if (broken || !character || !game::At<uint8_t*>(game::kPlayers)) return;
  Guarded([=] {
    int player = character[game::kCharacterPlayer];
    if (player < 0 || player > 1) return;
    bool cut = cutscene::Playing();
    bool want = settings.orbit && orbits[player].enabled && !cut && SplitScreen();
    Drive(player, 1, camera, character, want, cut);
  });
}

// Focuses depth of field from the orbit camera.
char __fastcall OnFocus(int64_t cut, int64_t out) {
  char result = reinterpret_cast<FocusFn>(game::Base() + game::kFocus)(cut, out);
  uintptr_t object = game::At<uintptr_t>(game::kGameObject);
  if (broken || !object || cutscene::Playing()) return result;
  int player = MainPlayer();
  const View* view = &orbits[player].views[0];
  if (SplitScreen()) {
    int index = game::At<int>(game::kCurrentViewport);
    player = -1;
    for (int k = 0; k < 2; ++k)
      if (*reinterpret_cast<int8_t*>(object + game::kViewports + game::kViewportPlayers + 6 * k) == index) player = k;
    if (player < 0) return result;
    view = &orbits[player].views[1];
  }
  auto character = game::At<uint8_t*>(game::kPlayers + 8 * player);
  if (!view->camera || view->blend <= 0.0f || !character) return result;
  auto m = reinterpret_cast<const float*>(view->camera + game::kCameraMatrix);
  auto p = reinterpret_cast<const float*>(character + game::kCharacterPosition);
  float dx = m[12] - p[0], dy = m[13] - (p[1] + kTargetHeight), dz = m[14] - p[2];
  *reinterpret_cast<float*>(object + game::kFocusDistance) = std::sqrt(dx * dx + dy * dy + dz * dz);
  return result;
}

// Blocks requests to turn split-screen off.
int64_t __fastcall OnCoopMode(uint8_t* viewports, int mode, int players) {
  if (mode == 3 && KeepSplit()) mode = 2;
  return reinterpret_cast<CoopModeFn>(game::Base() + game::kCoopMode)(viewports, mode, players);
}

// Applies the chosen split mode.
void __fastcall OnSplitDistance(uint8_t* viewports, float* dt, void* players) {
  reinterpret_cast<SplitDistanceFn>(game::Base() + game::kSplitDistance)(viewports, dt, players);
  if (*reinterpret_cast<int*>(viewports + game::kViewportCount) != 2) return;
  if (settings.splitMode) {
    *reinterpret_cast<int*>(viewports + game::kViewportSplitMode) = settings.splitMode;
    return;
  }
  if (!settings.alwaysSplit || !game::At<int>(game::kDynamicSplit)) return;
  *reinterpret_cast<float*>(viewports + game::kViewportDistance) = kFarApart;
}

}  // namespace

const Settings& Current() { return settings; }

void Reload(const Settings& s) {
  if (s.depthOfField && !settings.depthOfField) game::At<int>(game::kDofDisable) = 0;
  settings = s;
}

bool Install(const Settings& s, void (*frameTick)()) {
  settings = s;
  tick = frameTick;
  for (Orbit& orbit : orbits) orbit.enabled = s.startEnabled;
  bool ok = hook::Call(game::Base() + game::kCameraUpdateCall, game::Base() + game::kCameraUpdate,
                       reinterpret_cast<void*>(OnUpdate));
  for (uintptr_t site : game::kSplitUpdateCalls)
    ok &= hook::Call(game::Base() + site, game::Base() + game::kSplitUpdate, reinterpret_cast<void*>(OnSplitUpdate));
  ok &= hook::Call(game::Base() + game::kSplitDistanceCall, game::Base() + game::kSplitDistance,
                   reinterpret_cast<void*>(OnSplitDistance));
  for (uintptr_t site : game::kCoopOffCalls)
    ok &= hook::Call(game::Base() + site, game::Base() + game::kCoopMode, reinterpret_cast<void*>(OnCoopMode));
  for (uintptr_t site : game::kFocusCalls)
    ok &= hook::Call(game::Base() + site, game::Base() + game::kFocus, reinterpret_cast<void*>(OnFocus));
  return ok;
}

}  // namespace orbit
