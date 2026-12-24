#include "orbit_camera.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "cutscene.h"
#include "game.h"
#include "held_object.h"
#include "hook.h"
#include "input.h"
#include "keybinds.h"
#include "spell_wheel.h"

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
constexpr float kFlySpeed = 2.0f;   // World units per second of the freecam.
constexpr float kSteepest = 1.55f;  // Largest angle of the freecam up and down.
constexpr float kPullInRate = 0.75f;  // Speed of moving in toward the character.
constexpr float kInsideRate = 3.0f;   // Speed of moving in from behind a wall.
constexpr float kPushOutRate = 1.0f;  // Speed of moving back out.
constexpr float kSurfaceMargin = 0.05f;

constexpr float kFocusRate = 12.0f;       // Speed of centring on a held object.
constexpr float kReleaseRate = 4.0f;      // Speed of going back to the character.
constexpr float kCarryRate = 6.0f;        // Speed of moving over the character's shoulder.
constexpr float kPickupTime = 0.1f;       // Seconds a new hold may take to start carrying.
constexpr float kRestFall = 12.0f;        // Fastest that an object moves after a hold.
constexpr float kRestTime = 0.4f;         // Seconds the look controls are ignored after a hold.
constexpr float kRestTurn = 0.2f;         // Radians of looking around that end the view of an object.
constexpr float kRestWalk = 0.15f;        // Distance of walking that ends it.
constexpr float kRestLeast = 0.5f;        // Shorter looks at an object end with the hold.
constexpr float kSettled = 0.002f;        // Smaller shares of the way count as finished.
constexpr float kFollowRate = 8.0f;       // Speed of catching up with a held object.
constexpr float kJump = 0.5f;             // Movement in one frame that counts as a jump.
constexpr float kZoomRate = 2.5f;         // Speed of backing off to show the character.
constexpr float kHeldPerCount = 0.0032f;  // World units per mouse count.
constexpr float kHeldSpeed = 1.6f;        // World units per second at full stick.
constexpr float kCircleDistance = 1.0f;   // Closer characters turn the view less.
constexpr float kShoulder = 0.75f;        // Distance of the view to the right of a character carrying an object.
constexpr float kShoulderAhead = 0.9f;    // Closer objects bring the view back behind the character.
constexpr float kShoulderRoom = 0.45f;    // Reach of the picture to the side of that character at a depth of 1.
constexpr float kCarryDistance = 1.7f;    // Furthest that view gets from the character.
constexpr float kShoulderGap = 0.15f;     // Gap kept between that view and a wall beside the character.
constexpr float kLowSight = 0.65f;        // Heights of that view above the feet for low and high objects.
constexpr float kHighSight = 1.05f;
constexpr float kSightRise = 0.5f;        // Share of the object's height that raises the view.
constexpr float kHeadHeight = 0.45f;      // Height of a minifigure's head.
constexpr float kHeadRoom = 0.22f;        // Reach of the picture down to that head at a depth of 1.
constexpr float kTurnRate = 8.0f;         // Fastest turn in radians per second for each unit to a held object.
constexpr float kLeastAhead = 0.2f;       // Closer objects keep the direction of the view.
constexpr float kBlockedTime = 0.16f;     // Seconds to move in front of a wall with an object.
constexpr float kNearTime = 0.25f;        // Seconds to move away from a wall close behind the view.
constexpr float kBackTime = 0.6f;         // Seconds to move back out.
constexpr float kSideTime = 0.25f;        // Seconds to move away from a wall beside the character.
constexpr float kSideSlack = 0.4f;        // Gap beside the character that starts that movement.
constexpr float kGoalRate = 18.0f;        // Speed of reacting to a wall that appears.
constexpr float kFeeler = 0.35f;          // Sideways reach of the extra wall tests.
constexpr float kFeelerShare = 0.7f;      // Share of the way that those tests move the view.
constexpr float kSideRoom = 3.0f;         // Distance the character can be to the side.
constexpr float kPictureWidth = 0.6f;     // Reach of the picture to each side at a depth of 1.
constexpr float kPictureHeight = 0.3f;    // Reach of the picture up and down at a depth of 1.
constexpr float kMaxDepth = 8.0f;         // Furthest the camera backs off to show the character.

Settings settings;
void (*tick)();  // Called once per frame.
float frameDt;
bool mouseWanted;  // Set when an orbit uses the mouse.

// Blend state of an orbit on one game camera.
struct View {
  uint8_t* camera = nullptr;
  float blend = 0.0f;  // Goes from 0 for the game's camera to 1 for the orbit.
  float clear = 0.0f;  // Share of the distance allowed by collision.
  float clearSpeed = 0.0f;  // Change of that share per second.
  float clearGoal = 1.0f;   // Share that the camera glides to.
  float room = 0.0f;   // Smoothed distance that shows the character with a held object.
};
struct Orbit {
  bool enabled = false;  // Switched by the camera toggle.
  bool active = false;   // Set once the orbit has its starting angles.
  float yaw = 0.0f, pitch = 0.0f;
  float focus = 0.0f;       // Goes from 0 for the character to 1 for a held object.
  bool following = false;   // Set while an object is held.
  bool carrying = false;    // Set when that object moves with the character.
  bool resting = false;     // Set while the view stays on an object after a hold.
  float restTime = 0.0f;    // Seconds since that hold.
  float restTurn = 0.0f;    // Looking around since then.
  float heldTime = 0.0f;    // Seconds since the last pickup.
  float carry = 0.0f;       // Goes from 0 for the view behind the character to 1 for the shoulder.
  float restFeet[3] = {};   // The character's position at the end of that hold.
  float shoulder = 0.0f;    // Distance of the view to the right of the character.
  float shoulderSpeed = 0.0f;  // Change of that distance per second.
  float shoulderFree = 0.0f;   // Part of that distance in front of the wall.
  float pivot[3] = {};      // Place beside the head that the view turns around.
  float offYaw = 0.0f;      // Angles left to turn after a pickup.
  float offPitch = 0.0f;
  float object[3] = {};     // Centre of the view on the held object.
  float lag[3] = {};        // Offset of that centre after a jump.
  float character[3] = {};  // The character's position on the last frame.
  View views[2];            // Main and split-screen views.
};
Orbit orbits[2];

// Camera that the player flies without moving the character.
struct Freecam {
  bool on = false;
  bool placed = false;  // Set once it has its starting place.
  float yaw = 0.0f, pitch = 0.0f;
  float place[3] = {};
};
Freecam freecams[2];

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

float Smoothstep(float t) { return t * t * (3.0f - 2.0f * t); }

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

// Returns the length of a ray up to the first wall.
float ClearLength(const float* from, const float* ray) {
  float start[3] = {from[0], from[1], from[2]};
  float probe[3] = {ray[0], ray[1], ray[2]};
  if (!reinterpret_cast<RayTestFn>(game::Base() + game::kRayTest)(start, probe, 0.0f, 1.0f, 0, 0, 0xFFFF))
    memcpy(probe, ray, sizeof(probe));
  return std::sqrt(probe[0] * probe[0] + probe[1] * probe[1] + probe[2] * probe[2]);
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
  if (wanted < 1e-4f) return;
  float current = view.clear * wanted;
  float rate = allowed >= current ? kPushOutRate : current > surface ? kInsideRate : kPullInRate;
  view.clear += (allowed / wanted - view.clear) * std::min(rate * frameDt, 1.0f);
  for (int i = 0; i < 3; ++i) p[i] = from[i] + ray[i] * view.clear;
}

// Moves a value to a goal without sudden starts or stops.
void Glide(float& value, float& speed, float goal, float time) {
  float rate = 2.0f / time, left = std::exp(-rate * frameDt);
  float way = value - goal, step = (speed + rate * way) * frameDt;
  speed = (speed - rate * step) * left;
  value = goal + (way + step) * left;
}

// Glides the camera of a held object in front of walls.
void GlideOutOfWalls(View& view, const float* start, const float* from, const float* r, const float* u, float* p) {
  const float ray[3] = {p[0] - from[0], p[1] - from[1], p[2] - from[2]};
  float wanted = std::sqrt(ray[0] * ray[0] + ray[1] * ray[1] + ray[2] * ray[2]);
  if (wanted < 1e-4f) return;
  float hit = ClearLength(start, ray);
  bool blocked = hit < wanted - 1e-4f;
  float goal = blocked ? std::clamp(hit - kWallMargin, kMinDistance, wanted) : wanted;
  constexpr float kSides[4][2] = {{1.0f, 0.0f}, {-1.0f, 0.0f}, {0.0f, 1.0f}, {0.0f, -1.0f}};
  for (auto& side : kSides) {  // Reacts to corners before they block the view.
    float feeler[3];
    for (int i = 0; i < 3; ++i) feeler[i] = ray[i] + (r[i] * side[0] + u[i] * side[1]) * kFeeler * wanted;
    float length = std::sqrt(feeler[0] * feeler[0] + feeler[1] * feeler[1] + feeler[2] * feeler[2]);
    float clear = ClearLength(start, feeler);
    if (clear >= length - 1e-4f) continue;
    float limit = std::clamp(clear - kWallMargin, kMinDistance, wanted);
    goal = std::min(goal, wanted + (limit - wanted) * kFeelerShare);
  }
  bool inside = blocked && view.clear * wanted > std::max(hit - kSurfaceMargin, kMinDistance);
  float time = inside ? kBlockedTime : goal / wanted < view.clear ? kNearTime : kBackTime;
  view.clearGoal += (goal / wanted - view.clearGoal) * (1.0f - std::exp(-kGoalRate * frameDt));
  Glide(view.clear, view.clearSpeed, view.clearGoal, time);
  view.clear = std::clamp(view.clear, std::min(kMinDistance / wanted, 1.0f), 1.0f);
  for (int i = 0; i < 3; ++i) p[i] = from[i] + ray[i] * view.clear;
}

// Moves the centre of the orbit to a held object and back.
void FollowObject(Orbit& orbit, const float* object) {
  if (object) {
    float moved = 0.0f;
    for (int i = 0; i < 3; ++i) moved = std::max(moved, std::fabs(object[i] + orbit.lag[i] - orbit.object[i]));
    bool jumped = !orbit.following || moved > kJump;
    float left = std::exp(-kFollowRate * frameDt);
    for (int i = 0; i < 3; ++i) {
      if (orbit.focus <= 0.0f)
        orbit.lag[i] = 0.0f;
      else if (jumped)
        orbit.lag[i] = orbit.object[i] - object[i];
      orbit.lag[i] *= left;
      orbit.object[i] = object[i] + orbit.lag[i];
    }
  }
  orbit.following = object != nullptr;
  float goal = object ? 1.0f : 0.0f;
  orbit.focus = goal + (orbit.focus - goal) * std::exp(-(object ? kFocusRate : kReleaseRate) * frameDt);
  if (std::fabs(orbit.focus - goal) < kSettled) orbit.focus = goal;
}

// Turns the view with a character walking around a held object.
void CircleObject(Orbit& orbit, const float* object, const float* character) {
  if (object && orbit.focus > 0.0f) {
    float x = object[0] - character[0], z = object[2] - character[2];
    float before = std::atan2(object[0] - orbit.character[0], object[2] - orbit.character[2]);
    float turn = std::remainder(std::atan2(x, z) - before, 2.0f * kPi);
    float distance = std::hypot(x, z);
    orbit.yaw = std::remainder(orbit.yaw + turn * std::min(distance / kCircleDistance, 1.0f), 2.0f * kPi);
    float side = std::remainder(orbit.yaw - std::atan2(x, z), 2.0f * kPi);
    if (std::fabs(std::sin(side)) * distance > kSideRoom) {  // Turns back to a character leaving the picture.
      float limit = std::asin(kSideRoom / distance);
      if (std::fabs(side) > kPi / 2.0f) limit = kPi - limit;
      float back = std::copysign(limit, side) - side;
      orbit.yaw = std::remainder(orbit.yaw + back * (1.0f - std::exp(-kFollowRate * frameDt)), 2.0f * kPi);
    }
  }
  memcpy(orbit.character, character, sizeof(orbit.character));
}

// Decides whether the view stays on an object after a hold.
bool Rest(Orbit& orbit, const float* feet) {
  if (orbit.following && !orbit.resting) {
    if (orbit.focus < kRestLeast) return false;
    orbit.restTime = orbit.restTurn = 0.0f;
    memcpy(orbit.restFeet, feet, sizeof(orbit.restFeet));
  } else if (!orbit.resting) {
    return false;
  }
  orbit.restTime += frameDt;
  float walked = std::hypot(feet[0] - orbit.restFeet[0], feet[2] - orbit.restFeet[2]);
  return walked < kRestWalk && orbit.restTurn < kRestTurn;
}

// Follows an object that falls after a hold.
void FollowFall(const Orbit& orbit, const uint8_t* character, float* object) {
  memcpy(object, orbit.object, sizeof(orbit.object));
  if (!*reinterpret_cast<void* const*>(character + game::kCharacterTarget)) return;
  auto place = reinterpret_cast<const float*>(character + game::kCharacterTargetPlace);
  float moved = 0.0f;
  for (int i = 0; i < 3; ++i) moved = std::max(moved, std::fabs(place[i] - (orbit.object[i] - orbit.lag[i])));
  if (moved < kRestFall * frameDt + kSettled) memcpy(object, place, sizeof(orbit.object));
}

// Returns the distance from the camera to the place it turns around.
float ViewDistance(const Orbit& orbit) {
  float share = orbit.carrying ? orbit.carry : 0.0f;
  return settings.distance + (std::min(settings.distance, kCarryDistance) - settings.distance) * share;
}

// Finds the place that the view turns around.
void Pivot(const Orbit& orbit, const float* character, float* out) {
  float share = orbit.carrying ? orbit.carry : 0.0f;
  out[0] = character[0] + orbit.pivot[0] * share;
  out[1] = character[1] + kTargetHeight + (orbit.pivot[1] - kTargetHeight) * share;
  out[2] = character[2] + orbit.pivot[2] * share;
}

// Points the view over the character's shoulder at the object it carries.
void LineUp(Orbit& orbit, const View& view, const float* character, bool pickup) {
  if (!orbit.carrying) {
    for (int i = 0; i < 3; ++i) orbit.object[i] -= orbit.lag[i];
    std::fill(orbit.lag, orbit.lag + 3, 0.0f);
  }
  float x = orbit.object[0] - character[0], z = orbit.object[2] - character[2];
  float height = orbit.object[1] - character[1], ahead = std::max(std::hypot(x, z), kLeastAhead);
  float sight = std::clamp(kLowSight + (height - kLowSight) * kSightRise, kLowSight, kHighSight);
  // Lowers the view to keep the head in the picture near a wall.
  sight = std::min(sight, kHeadHeight + kHeadRoom * ViewDistance(orbit) * view.clear);

  float shoulder = kShoulder * std::min(ahead / kShoulderAhead, 1.0f);
  shoulder = std::min(shoulder, kShoulderRoom * ViewDistance(orbit) * view.clear);
  const float right[3] = {z / ahead, 0.0f, -x / ahead};
  float free = shoulder;
  if (settings.collision) {
    const float head[3] = {character[0], character[1] + sight, character[2]};
    float reach = shoulder + kSideSlack + kShoulderGap;
    const float ray[3] = {right[0] * reach, 0.0f, right[2] * reach};
    free = std::max(ClearLength(head, ray) - kShoulderGap, 0.0f);
    shoulder *= std::min(free / (shoulder + kSideSlack), 1.0f);
  }
  if (orbit.carrying) {
    Glide(orbit.shoulder, orbit.shoulderSpeed, shoulder, kSideTime);
    orbit.shoulder = std::max(orbit.shoulder, 0.0f);
  } else {
    orbit.shoulder = shoulder;
    orbit.shoulderSpeed = 0.0f;
  }
  orbit.shoulderFree = std::min(orbit.shoulder, free);
  orbit.pivot[0] = right[0] * orbit.shoulder;
  orbit.pivot[1] = sight;
  orbit.pivot[2] = right[2] * orbit.shoulder;

  orbit.carrying = true;
  float from[3];
  Pivot(orbit, character, from);
  x = orbit.object[0] - from[0];
  z = orbit.object[2] - from[2];
  float flat = std::hypot(x, z);
  float yaw = flat > kLeastAhead ? std::atan2(x, z) : orbit.yaw;
  float pitch = -std::atan2(orbit.object[1] - from[1], std::max(flat, kLeastAhead));
  if (pickup) {
    orbit.offYaw = std::remainder(orbit.yaw - yaw, 2.0f * kPi);
    orbit.offPitch = orbit.pitch - pitch;
  }
  float left = std::exp(-kFocusRate * frameDt);
  orbit.offYaw *= left;
  orbit.offPitch *= left;
  yaw += orbit.offYaw;
  pitch += orbit.offPitch;
  // Turns slowly when the character walks past the object.
  if (!pickup && std::fabs(orbit.offYaw) + std::fabs(orbit.offPitch) <= kSettled) {
    float limit = kTurnRate * ahead * frameDt;
    yaw = orbit.yaw + std::clamp(std::remainder(yaw - orbit.yaw, 2.0f * kPi), -limit, limit);
    pitch = orbit.pitch + std::clamp(pitch - orbit.pitch, -limit, limit);
  }
  orbit.yaw = std::remainder(yaw, 2.0f * kPi);
  orbit.pitch = pitch;
}

// Points the view at a place after a wall moved the camera.
void AimAt(const float* centre, const float* p, float* f, float* r, float* u) {
  const float way[3] = {centre[0] - p[0], centre[1] - p[1], centre[2] - p[2]};
  float flat = std::hypot(way[0], way[2]), length = std::hypot(flat, way[1]);
  if (length < kMinDistance || flat < length * 0.1f) return;
  for (int i = 0; i < 3; ++i) f[i] = way[i] / length;
  r[0] = way[2] / flat;
  r[1] = 0.0f;
  r[2] = -way[0] / flat;
  u[0] = f[1] * r[2];
  u[1] = f[2] * r[0] - f[0] * r[2];
  u[2] = -f[1] * r[0];
}

void BuildMatrix(const Orbit& orbit, View& view, const float* target, float* m) {
  float yaw = orbit.yaw, pitch = orbit.pitch;
  float f[3] = {std::sin(yaw) * std::cos(pitch), -std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
  float r[3] = {std::cos(yaw), 0.0f, -std::sin(yaw)};
  float u[3] = {f[1] * r[2], f[2] * r[0] - f[0] * r[2], -f[1] * r[0]};
  bool carrying = orbit.carrying && orbit.focus > 0.0f;
  float from[3];
  Pivot(orbit, target, from);
  float centre[3] = {from[0], from[1], from[2]}, p[3];
  float distance = ViewDistance(orbit);
  if (orbit.focus > 0.0f && !carrying) {  // Keeps the character in the picture.
    float t = orbit.focus, ahead = 0.0f, side = 0.0f, above = 0.0f;
    for (int i = 0; i < 3; ++i) {
      centre[i] += (orbit.object[i] - from[i]) * t;
      ahead += (centre[i] - from[i]) * f[i];
      side += (centre[i] - from[i]) * r[i];
      above += (centre[i] - from[i]) * u[i];
    }
    float depth = std::max(std::fabs(side) / kPictureWidth, std::fabs(above) / kPictureHeight);
    float room = std::max(distance, std::min(depth, kMaxDepth) + std::min(ahead, 0.0f));
    if (view.room <= 0.0f) view.room = distance;
    view.room += (room - view.room) * (1.0f - std::exp(-kZoomRate * frameDt));
    distance = view.room + std::max(ahead, 0.0f);
  } else {
    view.room = 0.0f;
  }
  for (int i = 0; i < 3; ++i) p[i] = centre[i] - f[i] * distance;
  if (settings.collision && orbit.focus > 0.0f) {
    float start[3] = {from[0], from[1], from[2]};
    if (carrying && orbit.shoulder > 0.0f) {  // Starts the wall tests outside a wall beside the character.
      float back = (1.0f - orbit.shoulderFree / orbit.shoulder) * orbit.carry;
      start[0] -= orbit.pivot[0] * back;
      start[2] -= orbit.pivot[2] * back;
    }
    GlideOutOfWalls(view, start, from, r, u, p);
  } else {
    view.clearSpeed = 0.0f;
    if (settings.collision) KeepOutOfWalls(view, from, p);
    view.clearGoal = view.clear;
  }
  if (orbit.focus > 0.0f && !carrying) AimAt(centre, p, f, r, u);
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

// Replaces the orbit's matrix with the freecam's.
void Fly(int player, float turn, float tilt, float* m) {
  Freecam& freecam = freecams[player];
  if (!freecam.placed) {
    freecam.yaw = std::atan2(m[8], m[10]);
    freecam.pitch = std::asin(std::clamp(-m[9], -1.0f, 1.0f));
    memcpy(freecam.place, m + 12, sizeof(freecam.place));
    freecam.placed = true;
  }
  freecam.yaw = std::remainder(freecam.yaw + turn, 2.0f * kPi);
  freecam.pitch = std::clamp(freecam.pitch + tilt, -kSteepest, kSteepest);
  float yaw = freecam.yaw, pitch = freecam.pitch;
  const float f[3] = {std::sin(yaw) * std::cos(pitch), -std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
  const float r[3] = {std::cos(yaw), 0.0f, -std::sin(yaw)};
  const float u[3] = {f[1] * r[2], f[2] * r[0] - f[0] * r[2], -f[1] * r[0]};
  float right = 0.0f, up = 0.0f, forward = 0.0f;
  if (!input::MenuOpen()) input::Fly(player, right, up, forward);
  float* p = freecam.place;
  for (int i = 0; i < 3; ++i) p[i] += (r[i] * right + f[i] * forward) * kFlySpeed * frameDt;
  p[1] += up * kFlySpeed * frameDt;
  const float rows[16] = {r[0], r[1], r[2], 0, u[0], u[1], u[2], 0, f[0], f[1], f[2], 0, p[0], p[1], p[2], 1};
  memcpy(m, rows, sizeof(rows));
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
    view.clear = 0.0f;
    const View& other = orbit.views[1 - role];
    if (!want && other.blend <= 0.0f) {
      orbit.active = false;
      orbit.resting = false;
      orbit.focus = 0.0f;
    }
    return false;
  }

  auto matrix = reinterpret_cast<float*>(camera + game::kCameraMatrix);
  if (!orbit.active) {  // Starts from the game camera's angles.
    orbit.yaw = std::atan2(matrix[8], matrix[10]);
    orbit.pitch = std::clamp(std::asin(std::clamp(-matrix[9], -1.0f, 1.0f)), kMinPitch, kMaxPitch);
    orbit.active = true;
  }
  if (view.clear <= 0.0f) view.clear = 1.0f;

  auto position = reinterpret_cast<const float*>(character + game::kCharacterPosition);
  float object[3];
  bool holding = want && held::Position(character, frameDt, object);
  bool carried = holding && held::Carried(player);
  bool pickup = holding && (!orbit.following || orbit.resting);
  bool choosing = want && wheel::Open(character);
  orbit.resting = want && !holding && !choosing && Rest(orbit, position);
  if (orbit.resting) FollowFall(orbit, character, object);
  orbit.heldTime = pickup ? 0.0f : orbit.heldTime + frameDt;
  // Keeps the shoulder view until the new object is carried.
  if (holding && orbit.carrying && orbit.heldTime < kPickupTime) carried = true;
  bool looking = holding || orbit.resting;
  if (!carried) CircleObject(orbit, holding ? object : nullptr, position);
  FollowObject(orbit, looking ? object : nullptr);
  if (carried || (orbit.resting && orbit.carrying))
    LineUp(orbit, view, position, pickup || !orbit.carrying);
  else if (holding || orbit.focus <= 0.0f)
    orbit.carrying = false;
  if (!orbit.carrying) orbit.carry = 0.0f;
  float goal = orbit.carrying && looking ? 1.0f : 0.0f;
  orbit.carry = goal + (orbit.carry - goal) * std::exp(-(looking ? kCarryRate : kReleaseRate) * frameDt);

  if (!choosing) wheel::Reset(player);
  bool flying = want && freecams[player].on;
  float turned = 0.0f, tilted = 0.0f;  // Looking around with the freecam.
  if (want && !input::MenuOpen()) {
    float x, y, mouseX, mouseY;
    input::Look(player, x, y, mouseX, mouseY);
    if (settings.mouseLook && (mouseX != 0.0f || mouseY != 0.0f || player == 0)) mouseWanted = true;
    if (choosing) {  // The mouse picks a spell instead of turning the view.
      if (settings.mouseLook) {
        float counts = settings.mouseSensitivity;
        wheel::Point(player, mouseX * counts, mouseY * counts);
      }
      mouseX = mouseY = 0.0f;
    }
    if (flying) {
      float counts = settings.mouseLook ? settings.mouseSensitivity * kRadiansPerCount : 0.0f;
      float turn = settings.gamepadSensitivity * frameDt;
      turned = x * kYawSpeed * turn + mouseX * counts;
      tilted = -y * kPitchSpeed * turn + mouseY * counts * (settings.invertY ? -1.0f : 1.0f);
    } else if (holding) {  // The look controls move a held object.
      float counts = settings.mouseLook ? kHeldPerCount * settings.leviosaSensitivity : 0.0f;
      float speed = kHeldSpeed * settings.leviosaSensitivity * frameDt;
      held::Move(player, x * speed + mouseX * counts, y * speed - mouseY * counts);
    } else {
      float counts = settings.mouseLook ? settings.mouseSensitivity : 0.0f;
      float turn = settings.gamepadSensitivity * frameDt;
      float across = x * kYawSpeed * turn + mouseX * kRadiansPerCount * counts;
      float down = -y * kPitchSpeed * turn + mouseY * kRadiansPerCount * counts * (settings.invertY ? -1.0f : 1.0f);
      if (orbit.resting) {
        if (orbit.restTime > kRestTime) orbit.restTurn += std::hypot(across, down);
      } else {
        float lowest = std::min(orbit.pitch, kMinPitch), highest = std::max(orbit.pitch, kMaxPitch);
        orbit.pitch = std::clamp(orbit.pitch + down, lowest, highest);
        orbit.yaw = std::remainder(orbit.yaw + across, 2.0f * kPi);
      }
    }
  }
  if (holding) held::Steer(player, orbit.yaw, settings.mouseLook, !flying && input::RotateHeld(player));

  float orbitMatrix[16];
  BuildMatrix(orbit, view, position, orbitMatrix);
  if (flying) Fly(player, turned, tilted, orbitMatrix);
  float t = Smoothstep(view.blend);
  if (t < 1.0f) {  // Leaves the game's camera state alone during a blend.
    BlendCamera(matrix, orbitMatrix, t, matrix);
    return true;
  }
  memcpy(matrix, orbitMatrix, sizeof(orbitMatrix));

  float look[3] = {position[0], position[1] + kTargetHeight, position[2]};
  if (role == 1) {  // Split-screen shifts the picture to centre this point.
    float away = std::hypot(std::hypot(look[0] - matrix[12], look[1] - matrix[13]), look[2] - matrix[14]);
    for (int i = 0; i < 3; ++i) look[i] = matrix[12 + i] + matrix[8 + i] * std::max(away, kMinDistance);
  }

  // Copies the orbit into the game's camera state.
  memcpy(camera + game::kCameraPosition, matrix + 12, 3 * sizeof(float));
  memcpy(camera + game::kCameraTarget, look, sizeof(look));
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

bool mainDriven;  // Set while the mod moves the main camera.

// Updates the orbit on the main camera.
void UpdateFrame() {
  mainDriven = false;
  if (settings.skipCutscenes) cutscene::AllowSkip();
  if (!settings.depthOfField) game::At<int>(game::kDofDisable) = 2;
  frameDt = FrameSeconds();
  held::BeginFrame();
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
    if (input::Pressed(keybinds::kCameraToggle, player)) orbits[player].enabled = !orbits[player].enabled;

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
  uint32_t still = 0;  // Input slots of the players flying a camera.
  for (int player = 0; player < 2; ++player) {
    Freecam& freecam = freecams[player];
    if (input::Pressed(keybinds::kFreecam, player)) {
      freecam.on = !freecam.on;
      freecam.placed = false;
    }
    bool own = settings.orbit && orbits[player].enabled && !cut && !ViewingDisplay(camera) && Human(player);
    freecam.on = freecam.on && (SplitScreen() ? own && settings.splitFreecam : want && player == main);
    if (freecam.on) still |= input::Slots(player);
  }
  keybinds::Freeze(still);
  mainDriven = Drive(main, 0, camera, character, want, cut);
  if (!mainDriven) return;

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
    bool split = SplitScreen();
    bool want = settings.orbit && orbits[player].enabled && !cut && split && !ViewingDisplay(main);
    Drive(player, 1, camera, character, want, cut);
    // The game draws a lone player through this camera.
    if (mainDriven && !split && !(Human(0) && Human(1)))
      memcpy(camera + game::kCameraMatrix, main + game::kCameraMatrix, 16 * sizeof(float));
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
  auto camera = game::At<const uint8_t*>(game::kMainCamera);
  if (camera && ViewingDisplay(camera)) {
    // Only the main camera can frame a hub display.
    *reinterpret_cast<int*>(viewports + game::kViewportSplitMode) = 0;
    *reinterpret_cast<float*>(viewports + game::kViewportDistance) = 0.0f;
    return;
  }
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
  ok &= held::Install();
  ok &= wheel::Install();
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
