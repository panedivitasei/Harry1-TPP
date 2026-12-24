#include "held_object.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "game.h"
#include "hook.h"
#include "orbit_camera.h"

namespace held {
namespace {

using SteerFn = void(__fastcall*)(uint8_t* steering, uint8_t* caster, uint8_t* body, uint8_t* area, float* push,
                                  float scale);
using MoveGoalFn = void(__fastcall*)(uint8_t* steering, float seconds, uint8_t* area);
using PullFn = void(__fastcall*)(uint8_t* steering, uint8_t* body, uint8_t* area, float* force, float* pull,
                                 float seconds, void* world);
using PhysicsFn = uint8_t*(__fastcall*)(void* world);
using TurnFn = int64_t(__fastcall*)(uint8_t* steering, uint8_t* body, uint8_t* area, float* spin, float seconds,
                                   const float* rotation);
using ApplyForceFn = int64_t(__fastcall*)(uint8_t* object, float* force, float* point);
using DragFn = void(__fastcall*)(uint8_t* steering, uint8_t* body);
using SnapFn = float(__fastcall*)(uint8_t* gizmo, uint8_t* entry, float* force, int64_t unused, void* world);
using BodyPositionFn = void(__fastcall*)(uint8_t* body, float* out);
using WakeFn = void(__fastcall*)(uint8_t* rigid);
using StartJoinFn = void(__fastcall*)(uint8_t* gizmo, uint8_t* entry, float* joint, uint8_t* other, float* otherJoint,
                                     void* world);
using RotationFn = void(__fastcall*)(const float* matrix, float* out);
using ObjectMatrixFn = void(__fastcall*)(void* model, float* out);
using PartsFn = uint8_t*(__fastcall*)(uint8_t* gizmo);
using RayTestFn = int(__fastcall*)(float* start, float* ray, float radius, float unused, int a5, int16_t flags,
                                   uint16_t mask);
using GroundFn = float(__fastcall*)(void* character, float* position, float radius, int mask);
using StateFn = int64_t(__fastcall*)(uint8_t* character);
using ChoosePadFn = void(__fastcall*)(uint8_t* character, uint8_t** pad, int64_t unused);
using HasAnimationFn = bool(__fastcall*)(void* animations, int id);
using TargetFn = int64_t(__fastcall*)(uint8_t* character, int kind, uint8_t* gizmo, char flags, int piece);
using PieceOutsideFn = int64_t(__fastcall*)(uint8_t* gizmo, uint8_t* entry);
using FindGizmoFn = uint8_t*(__fastcall*)(uint8_t* manager, uint8_t* character);
using FindPieceFn = uint8_t*(__fastcall*)(uint8_t* gizmo, uint8_t* character);

constexpr float kPi = 3.14159265f;
constexpr float kReach = 0.6f;         // Distance the goal can lead the object.
constexpr float kFollowRate = 20.0f;   // Speed of closing in on the goal.
constexpr float kMaxStep = 0.5f;       // Largest share of the way covered in one tick.
constexpr float kTopSpeed = 12.0f;     // World units per second.
constexpr float kAcceleration = 24.0f;  // Rise of the speed limit after a pickup.
constexpr float kStandingSpeed = 0.1f;
constexpr float kLeash = 5.0f;          // Distance a carried object can get from the caster.
constexpr float kSwingRadius = 1.0f;    // Closer objects swing around the caster at this distance's rate.
constexpr float kSteepestDown = 1.3f;   // Angles of a carried object from the line of sight's start.
constexpr float kSteepestUp = 1.0f;
constexpr float kBlocked = 0.1f;        // Smaller shares of the way covered in a tick count as blocked.
constexpr float kBlockedTime = 0.1f;    // Seconds until an object counts as blocked.
constexpr float kBlockedLead = 0.3f;    // Distance to the goal that counts as blocked for a still object.
constexpr float kPress = 0.06f;         // Distance the goal can lead a blocked object.
constexpr float kCloseBy = 0.7f;        // Closest a carried object gets to the caster.
constexpr float kLetGo = 0.25f;         // Movement of the goal that ends a join.
constexpr float kJoinRate = 12.0f;      // Speed of closing in on a join.
constexpr float kShareRate = 0.3f;      // Part of a change in that share taken over in one tick.
constexpr float kLeastStep = 0.002f;    // Smaller steps never count as blocked.
constexpr float kRetry = 0.3f;          // Distance from a failed join that allows another.
constexpr float kPlaneGrip = 0.25f;     // Distance that brings an object back to the plane of a wall.
constexpr float kPlaneSpare = 0.1f;     // Distance the caster backs off to take an object off that plane.
constexpr float kPlaneLeast = 0.3f;     // Closer casters take the object off that plane.
constexpr float kPlaneEdge = 1.0f;      // Width of the plane past the sides of the wall.
constexpr float kStepOut = 0.4f;        // Distance off the plane that clears an obstacle beside the object.
constexpr float kStepRoom = 0.5f;        // Free way beside the object that such a step needs.
constexpr float kStepOutRate = 4.0f;    // World units per second.
constexpr float kStepBackRate = 1.0f;
constexpr float kStepTime = 0.4f;       // Seconds off the plane after the last obstacle.
constexpr float kPlaneAngle = 0.35f;    // Cosine of the widest angle to that plane.
constexpr float kWeightTime = 0.4f;     // Seconds that full weight takes to follow a movement.
constexpr float kTwist = 1.9f;          // Radians of rotation per world unit of movement.
constexpr float kMaxTwist = 1.0f;       // Angle the target can lead the object's rotation.
constexpr int kQuarter = 6;            // Steps in a right angle.
constexpr float kTurnStep = kPi / 2.0f / kQuarter;  // Angle of one step.
constexpr int kMostSteps = 2;          // Most steps in one tick.
constexpr float kCloser = 1e-4f;       // Smallest difference that counts as a better match.
constexpr float kUpright = 0.05f;       // Angle that counts as upright.
constexpr float kPickUpLift = 0.1f;     // The game's own lift at a pickup.
constexpr float kUnderside = 0.05f;     // Depth below an object's middle where the search for the ground starts.
constexpr float kNoHit = 0.01f;         // Closer hits belong to the object itself.
constexpr float kFaceRate = 10.0f;      // Speed of turning the caster to the object.
constexpr float kSnapRate = 8.0f;       // Speed of closing in on a snap target.
constexpr float kPullAway = 1.0f;       // Goal speed that breaks a snap.
constexpr float kPullAwayTime = 0.25f;  // Seconds without a snap after pulling away.
constexpr float kToward = 0.7f;         // Cosine that counts as moving to the target.
constexpr float kJoinRange = 1.0f;      // Distance for lining up with a target.
constexpr float kPosedJoinRange = 0.4f;  // The same distance after the player turns the piece.
constexpr float kPickUpRange = 3.0f;    // Distance to a piece left outside its area.
constexpr float kLostDepth = 3.0f;      // Pieces below this are lost.
constexpr uint8_t kStickCentre = 127;

// Steering of each player's held object.
struct Control {
  bool active = false;
  bool mouse = false;        // Set when the mouse moves the object.
  float yaw = 0.0f;          // Direction of the view.
  bool rotate = false;       // Set when the look controls turn the object.
  float x = 0.0f, y = 0.0f;  // Movement not used yet.
  float pending[2] = {};     // Movement held back by the object's weight.
  float place[3] = {};       // The object's position when that was last checked.
  bool rotated = false;      // Set when that movement turns the object.
  bool snapped = false;      // Set while the object is pulled to a snap target.
  float limit = 0.0f;        // Speed limit of the object.
  float leash = 0.0f;        // Distance allowed from the caster.
  float closest = 0.0f;      // Distance the object keeps from the caster.
  bool started = false;      // Set after the first tick of a pickup.
  bool walking = false;      // Set while a walk replaces the spell's pose.
  int16_t pose = 0;          // The spell's own animation.
  bool carrying = false;     // Set while the object moves with the caster.
  bool flat = false;         // Set while the object stays on the plane of a wall.
  bool left = false;         // Set from leaving that plane until the object is clear of it.
  float backOff = 0.0f;      // Distance of the caster that ends that.
  float out = 0.0f;          // Distance of the goal in front of that plane.
  float passing = 0.0f;      // Seconds left in front of an obstacle.
  float wall = 0.0f;         // Direction along the plane that a step did not clear.
  float walled = 0.0f;       // Place on the plane where that happened.
  float last[3] = {};        // The object's position on the last tick.
  float sent[3] = {};        // Velocity given to the object on that tick.
  float stuck[3] = {};       // Seconds the object has been blocked along each axis.
  float share[3] = {1.0f, 1.0f, 1.0f};  // Share of its planned steps the object covers along each axis.
  float next[3] = {};        // Velocity of the next tick.
  bool planned = false;      // Set while that velocity is known.
  bool joining = false;      // Set while the game joins the piece to another.
  float grip[3] = {};        // The goal at the start of that.
  bool failed = false;       // Set after a join that did not finish.
  float failure[3] = {};     // Place of that join.
  bool turned = false;       // Set once the rotation is known.
  bool righting = false;     // Set while the game turns a new pickup upright.
  bool posed = false;        // Set after the player turns the object.
  bool aimed = false;        // Set once the last goal is known.
  float goal[3] = {};        // The goal on the last tick.
  float moved[3] = {};       // Movement of the goal in this tick.
  float free = 0.0f;         // Seconds left without a snap.
  float feet[3] = {};        // The caster's position on the last tick.
  float rotation[4] = {};    // Rotation the object turns to.
  bool stepping = false;     // Set while the object turns in steps.
  float twist[2] = {};       // Turn and tilt not used yet.
  int spin = 0, lean = 0;    // Steps turned and tilted.
  float base[4] = {};        // Rotation before those steps.
  float lag = 0.0f;          // Angle left to turn.
  float direction = 0.0f;    // Direction from the caster to a carried object.
};
Control controls[2];

// The object being moved right now.
struct Held {
  uint8_t* steering = nullptr;
  uint8_t* body = nullptr;
  float velocity[3] = {};
  float seconds = 0.0f;
  float lift = 0.0f;  // Speed that cancels gravity for one tick.
};
Held moving;

template <class T>
T& Field(void* object, int offset) {
  return *reinterpret_cast<T*>(static_cast<uint8_t*>(object) + offset);
}

template <class Fn>
Fn Game(uintptr_t rva) {
  return reinterpret_cast<Fn>(game::Base() + rva);
}

Control* ControlOf(const uint8_t* character) {
  for (int player = 0; player < 2; ++player)
    if (character && game::At<uint8_t*>(game::kPlayers + 8 * player) == character) return &controls[player];
  return nullptr;
}

Control* SteeredBy(uint8_t* steering) { return ControlOf(steering - game::kCharacterSteering); }

bool Levitating(uint8_t* character) {
  int levitating = game::At<int>(game::kLevitateState);
  return levitating >= 0 && Field<int16_t>(character, game::kCharacterState) == levitating &&
         Field<uint8_t*>(character, game::kCharacterHeld);
}

// Returns the speed of a character that may walk during the spell.
float WalkingSpeed(uint8_t* character) {
  Control* control = ControlOf(character);
  auto pad = Field<uint8_t*>(character, game::kCharacterPad);
  if (!control || !control->active || !pad || !Levitating(character)) return 0.0f;
  if (control->carrying && control->rotate) return 0.0f;
  auto velocity = &Field<float>(character, game::kCharacterVelocity);
  float speed = std::hypot(velocity[0], velocity[2]);
  return std::max(Field<float>(pad, game::kPadSpeed), speed > kStandingSpeed ? speed : 0.0f);
}

void BodyPosition(uint8_t* body, float* out) {
  float position[4] = {};
  Game<BodyPositionFn>(game::kBodyPosition)(body, position);
  memcpy(out, position, 3 * sizeof(float));
}

uint8_t* Motion(uint8_t* body) {
  auto rigid = Field<uint8_t*>(body, game::kBodyRigid);
  return rigid ? Field<uint8_t*>(rigid, game::kRigidMotion) : nullptr;
}

// Returns the physics body behind an object of the game.
uint8_t* ObjectRigid(uint8_t* object) {
  auto model = Field<uint8_t*>(object, game::kObjectModel);
  return model ? Field<uint8_t*>(model, game::kModelRigid) : nullptr;
}

float Dot(const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

float Distance(const float* a, const float* b) {
  const float offset[3] = {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
  return std::sqrt(Dot(offset, offset));
}

uint32_t Flags(uint8_t* gizmo) { return Field<uint32_t>(gizmo, game::kGizmoFlags); }

// Tells whether the game itself keeps pieces near an area.
bool Bounded(uint8_t* area) {
  constexpr uint16_t limits = game::kAreaClamped | game::kAreaMargins | game::kAreaAxes;
  return (Field<uint16_t>(area, game::kAreaFlags) & limits) != 0 ||
         (Flags(area - game::kGizmoArea) & game::kGizmoReturns) != 0;
}

// Tells whether objects can leave an area.
bool Open(uint8_t* area) {
  bool returns = (Flags(area - game::kGizmoArea) & game::kGizmoReturns) != 0;
  return !orbit::Current().leviosaCollision && (returns || !Bounded(area));
}

// Converts the goal to a place in the world.
void ReadGoal(uint8_t* steering, float* world) {
  auto goal = &Field<float>(steering, game::kSteeringGoal);
  auto matrix = &Field<float>(steering, game::kSteeringMatrix);
  for (int i = 0; i < 3; ++i)
    world[i] = goal[0] * matrix[i] + goal[1] * matrix[4 + i] + goal[2] * matrix[8 + i] + matrix[12 + i];
}

// Puts the goal at a place in the world.
void WriteGoal(uint8_t* steering, const float* world) {
  auto goal = &Field<float>(steering, game::kSteeringGoal);
  auto matrix = &Field<float>(steering, game::kSteeringMatrix);
  const float offset[3] = {world[0] - matrix[12], world[1] - matrix[13], world[2] - matrix[14]};
  for (int i = 0; i < 3; ++i) goal[i] = Dot(offset, matrix + 4 * i);
}

// Finds the ground below an object without mistaking the object for it.
float GroundBelow(const float* object) {
  float position[4] = {object[0], object[1] - kUnderside, object[2]};
  float ground = Game<GroundFn>(game::kGround)(nullptr, position, 0.0f, -1);
  return ground < position[1] - kNoHit ? ground : game::kNoGround;
}

// Pulls a point to within a distance of another.
void Tether(const float* centre, float* point, float length) {
  float distance = Distance(point, centre);
  if (distance <= length) return;
  for (int i = 0; i < 3; ++i) point[i] = centre[i] + (point[i] - centre[i]) * length / distance;
}

// Range of the goal along the area's own axes.
struct Limits {
  float width, depth, low, high;
};
Limits LimitsOf(uint8_t* area) {
  auto size = &Field<float>(area, game::kAreaSize);  // Half width, half depth and height.
  uint16_t flags = Field<uint16_t>(area, game::kAreaFlags);
  if (flags & game::kAreaClamped) return {size[0], size[1], 0.0f, size[2]};
  if (flags & (game::kAreaMargins | game::kAreaAxes)) return {size[0], size[1], -size[2] * 0.5f, size[2] * 0.5f};
  return {size[0], size[1], -Field<float>(area - game::kGizmoArea, game::kGizmoBottom), size[2]};
}

bool Wall(uint8_t* area) { return Field<int>(area, game::kAreaShape) == game::kAreaWall; }

// Moves a goal without pushing it past a limit.
float Push(float from, float by, float low, float high) {
  return std::clamp(from + by, std::min(from, low), std::max(from, high));
}

// Moves the goal along the area with the player's input.
void MoveGoal(const Control& control, uint8_t* steering, uint8_t* body, uint8_t* area) {
  auto goal = &Field<float>(steering, game::kSteeringGoal);
  auto matrix = &Field<float>(steering, game::kSteeringMatrix);
  bool wall = Wall(area);
  int second = wall ? 1 : 2;
  const float right[3] = {std::cos(control.yaw), 0.0f, -std::sin(control.yaw)};
  const float forward[3] = {std::sin(control.yaw), 0.0f, std::cos(control.yaw)};
  float across = control.x, along = control.y;
  if (wall) {
    if (Dot(right, matrix) < 0.0f) across = -across;
  } else {
    across = control.x * Dot(right, matrix) + control.y * Dot(forward, matrix);
    along = control.x * Dot(right, matrix + 8) + control.y * Dot(forward, matrix + 8);
  }

  float world[3], offset[3];
  BodyPosition(body, world);
  for (int i = 0; i < 3; ++i) offset[i] = world[i] - matrix[12 + i];
  const float object[2] = {Dot(offset, matrix), Dot(offset, matrix + 4 * second)};
  const float from[2] = {goal[0], goal[second]};
  float to[2] = {from[0] + across, from[1] + along};
  if (Bounded(area)) {
    Limits limits = LimitsOf(area);
    to[0] = Push(from[0], across, -limits.width, limits.width);
    to[1] = Push(from[1], along, wall ? limits.low : -limits.depth, wall ? limits.high : limits.depth);
  }
  float before = std::hypot(from[0] - object[0], from[1] - object[1]);
  float after = std::hypot(to[0] - object[0], to[1] - object[1]);
  float reach = std::max(kReach, before);
  if (after > reach)
    for (int i = 0; i < 2; ++i) to[i] = object[i] + (to[i] - object[i]) * reach / after;
  goal[0] = to[0];
  goal[second] = to[1];
}

// Brings the goal back inside the limits of an area.
void KeepInside(uint8_t* steering, uint8_t* area) {
  if (!Bounded(area)) return;
  auto goal = &Field<float>(steering, game::kSteeringGoal);
  Limits limits = LimitsOf(area);
  goal[0] = std::clamp(goal[0], -limits.width, limits.width);
  if (Wall(area))
    goal[1] = std::clamp(goal[1], limits.low, limits.high);
  else
    goal[2] = std::clamp(goal[2], -limits.depth, limits.depth);
}

// Multiplies two rotations stored as x, y, z, w.
void Multiply(const float* a, const float* b, float* out) {
  const float r[4] = {a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1],
                      a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0],
                      a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3],
                      a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2]};
  float size = std::sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2] + r[3] * r[3]);
  for (int i = 0; i < 4; ++i) out[i] = size > 0.0f ? r[i] / size : b[i];
}

// Turns a rotation around an axis of the world.
void Rotate(float* rotation, const float* axis, float angle) {
  float s = std::sin(angle * 0.5f);
  const float turn[4] = {axis[0] * s, axis[1] * s, axis[2] * s, std::cos(angle * 0.5f)};
  Multiply(turn, rotation, rotation);
}

// Finds the nearest rotation made of right angles and returns how close it is.
float RightAngles(const float* rotation, float* out) {
  int order[4] = {0, 1, 2, 3};
  std::sort(order, order + 4, [&](int a, int b) { return std::fabs(rotation[a]) > std::fabs(rotation[b]); });
  float best = 0.0f;
  for (int count : {1, 2, 4}) {  // These rotations have 1, 2 or 4 equal parts.
    float part = 1.0f / std::sqrt(static_cast<float>(count)), match = 0.0f;
    for (int i = 0; i < count; ++i) match += std::fabs(rotation[order[i]]) * part;
    if (match < best + kCloser) continue;
    best = match;
    for (int i = 0; i < 4; ++i) out[order[i]] = i < count ? std::copysign(part, rotation[order[i]]) : 0.0f;
  }
  return best;
}

constexpr float kAcross[3] = {1.0f, 0.0f, 0.0f};
constexpr float kUp[3] = {0.0f, 1.0f, 0.0f};

// Finds the steps nearest to the object's rotation.
void FindSteps(Control& control) {
  float best = 0.0f;
  for (int lean = 0; lean < kQuarter; ++lean) {
    for (int spin = 0; spin < 4 * kQuarter; ++spin) {
      float rest[4], base[4];
      memcpy(rest, control.rotation, sizeof(rest));
      Rotate(rest, kUp, -spin * kTurnStep);
      Rotate(rest, kAcross, -lean * kTurnStep);
      float match = RightAngles(rest, base);
      if (match < best + kCloser) continue;
      best = match;
      control.spin = spin;
      control.lean = lean;
      memcpy(control.base, base, sizeof(base));
    }
  }
}

// Tilts the object by whole steps.
void Lean(Control& control, int steps) {
  if (control.lean % kQuarter == 0) {  // Picks the side of the object that faces the view.
    int quarter = static_cast<int>(std::lround((control.yaw - control.spin * kTurnStep) / (kQuarter * kTurnStep)));
    Rotate(control.base, kAcross, control.lean * kTurnStep);
    Rotate(control.base, kUp, -quarter * kQuarter * kTurnStep);
    control.spin += quarter * kQuarter;
    control.lean = 0;
  }
  control.lean += std::cos(control.yaw - control.spin * kTurnStep) < 0.0f ? -steps : steps;
}

// Turns the object in steps with the look controls.
void TurnInSteps(Control& control) {
  if (!control.stepping) FindSteps(control);
  control.stepping = true;
  const float moves[2] = {-control.x, control.y};
  for (int i = 0; i < 2; ++i) {
    float& twist = control.twist[i];
    twist += moves[i] * kTwist;
    int steps = static_cast<int>(twist / kTurnStep);
    if (steps == 0) continue;
    twist -= steps * kTurnStep;
    if (control.lag > kMaxTwist) continue;  // Waits for the object to catch up.
    control.twist[1 - i] = 0.0f;
    steps = std::clamp(steps, -kMostSteps, kMostSteps);
    if (i == 0)
      control.spin += steps;
    else
      Lean(control, steps);
  }
  memcpy(control.rotation, control.base, sizeof(control.rotation));
  Rotate(control.rotation, kAcross, control.lean * kTurnStep);
  Rotate(control.rotation, kUp, control.spin * kTurnStep);
}

// Moves a new pickup to the place the game would lift it to.
void ResetGoal(uint8_t* steering, uint8_t* caster, uint8_t* area, const float* object, float* world) {
  uint8_t* gizmo = area - game::kGizmoArea;
  auto feet = &Field<float>(caster, game::kCharacterPosition);
  auto centre = &Field<float>(gizmo, game::kGizmoPosition);
  auto offset = &Field<float>(gizmo, game::kGizmoOffset);
  float apart = std::hypot(feet[0] - centre[0] - offset[0], feet[2] - centre[2] - offset[2]);
  if (apart > Field<float>(gizmo, game::kGizmoRadius)) {  // Starts from an object far from its area.
    float ground = GroundBelow(object);
    memcpy(world, object, 3 * sizeof(float));
    world[1] += kPickUpLift;
    if (ground < game::kNoGround && !Wall(area))
      world[1] = std::max(world[1], ground + std::min(Field<float>(area, game::kAreaHeight), kReach));
    return;
  }
  auto goal = &Field<float>(steering, game::kSteeringGoal);
  bool clamped = (Field<uint16_t>(area, game::kAreaFlags) & (game::kAreaClamped | game::kAreaMargins)) != 0;
  WriteGoal(steering, world);
  if (Wall(area)) {
    goal[2] = 0.0f;
  } else {
    goal[1] = clamped ? 0.0f : std::max(Field<float>(area, game::kAreaHeight) - game::At<float>(game::kGoalSink), 0.0f);
  }
  if (clamped) {
    Limits limits = LimitsOf(area);
    goal[0] = std::clamp(goal[0], -limits.width, limits.width);
    goal[1] = std::clamp(goal[1], limits.low, limits.high);
    goal[2] = std::clamp(goal[2], -limits.depth, limits.depth);
  }
  ReadGoal(steering, world);
}

// Returns the height of the goal after tilting the line from above the caster.
float Raise(float goal, float object, float start, float distance, const Control& control) {
  if (control.stuck[1] > kBlockedTime && (goal - object) * control.y < 0.0f) goal = object;
  distance = std::max(distance, kReach);
  float angle = std::atan2(goal - start, distance);
  angle = Push(angle, control.y / std::max(distance, kSwingRadius), -kSteepestDown, kSteepestUp);
  float top = std::sqrt(std::max(control.leash * control.leash - distance * distance, 0.0f));
  return start + std::min(std::tan(angle) * distance, std::max(top - kSightHeight, goal - start));
}

// Tells whether a carried object stays on the plane of its wall.
bool StaysOnPlane(Control& control, uint8_t* steering, uint8_t* area, const float* goal, const float* feet) {
  if (!Wall(area)) return false;
  auto matrix = &Field<float>(steering, game::kSteeringMatrix);
  const float offset[3] = {goal[0] - matrix[12], goal[1] - matrix[13], goal[2] - matrix[14]};
  const float caster[3] = {feet[0] - matrix[12], feet[1] - matrix[13], feet[2] - matrix[14]};
  float away = std::fabs(Dot(caster, matrix + 8)), across = Dot(offset, matrix);
  if (away < kPlaneLeast || std::fabs(across) > LimitsOf(area).width + kPlaneEdge) return false;
  if (std::fabs(across - Dot(caster, matrix)) * kPlaneAngle > away) return false;
  if (control.flat) {
    control.backOff = std::min(control.backOff, away + kPlaneSpare);
    return away < control.backOff;
  }
  bool close = std::fabs(Dot(offset, matrix + 8)) <= kPlaneGrip;
  if (!close) control.left = false;
  if (!close || control.left) return false;
  control.backOff = away + kPlaneSpare;
  return true;
}

// Keeps the goal of a carried object from going into its wall.
void KeepInFront(uint8_t* steering, uint8_t* area, const float* feet, float* goal) {
  if (!Wall(area)) return;
  auto matrix = &Field<float>(steering, game::kSteeringMatrix);
  const float offset[3] = {goal[0] - matrix[12], goal[1] - matrix[13], goal[2] - matrix[14]};
  const float caster[3] = {feet[0] - matrix[12], feet[1] - matrix[13], feet[2] - matrix[14]};
  float off = Dot(offset, matrix + 8), away = Dot(caster, matrix + 8);
  if (std::fabs(away) < kPlaneLeast || std::fabs(Dot(offset, matrix)) > LimitsOf(area).width + kPlaneEdge) return;
  if (off * away >= 0.0f) return;
  for (int i = 0; i < 3; ++i) goal[i] -= matrix[8 + i] * off;
}

// Tells whether a step in front of the plane leads past an obstacle.
bool CanPass(const float* matrix, const float* object, const float* goal, float side) {
  const float offset[3] = {object[0] - matrix[12], object[1] - matrix[13], object[2] - matrix[14]};
  const float way[3] = {goal[0] - object[0], goal[1] - object[1], goal[2] - object[2]};
  float out = kStepOut * side - Dot(offset, matrix + 8);
  float length = std::copysign(kStepRoom, Dot(way, matrix));
  float start[3], ray[3];
  for (int i = 0; i < 3; ++i) {
    start[i] = object[i] + matrix[8 + i] * out;
    ray[i] = matrix[i] * length;
  }
  return !Game<RayTestFn>(game::kRayTest)(start, ray, 0.0f, 1.0f, 0, 0, 0xFFFF);
}

// Moves the goal in front of the plane to pass an obstacle beside the object.
void PassObstacle(Control& control, const float* matrix, const float* object, const float* goal, float side,
                  float front, float seconds) {
  bool blocked = false;
  for (int i = 0; i < 3; i += 2) blocked |= std::fabs(matrix[i]) > 0.5f && control.stuck[i] > kBlockedTime;
  const float offset[3] = {object[0] - matrix[12], object[1] - matrix[13], object[2] - matrix[14]};
  const float way[3] = {goal[0] - object[0], goal[1] - object[1], goal[2] - object[2]};
  float across = Dot(offset, matrix), toward = std::copysign(1.0f, Dot(way, matrix));
  if (blocked && front > kStepOut - kPress) {  // Remembers an obstacle that reaches further out.
    control.wall = toward;
    control.walled = across;
    control.passing = 0.0f;
  }
  if (std::fabs(across - control.walled) > kRetry) control.wall = 0.0f;
  bool tries = blocked && control.x != 0.0f && control.wall != toward;
  if (tries && CanPass(matrix, object, goal, side)) control.passing = kStepTime;
  control.passing = std::max(control.passing - seconds, 0.0f);
  if (control.passing > 0.0f) {
    control.out = std::min(control.out + kStepOutRate * seconds, kStepOut);
  } else if (control.out > 0.0f) {  // Waits for an object that rests on the front of an obstacle.
    float back = std::max(control.out - kStepBackRate * seconds, std::min(front - kPress, control.out));
    control.out = std::max(back, 0.0f);
  }
}

// Moves the goal with the caster.
void CarryObject(Control& control, uint8_t* steering, uint8_t* caster, uint8_t* body, uint8_t* area, bool carrying) {
  float goal[3], object[4] = {};
  ReadGoal(steering, goal);
  BodyPosition(body, object);
  auto feet = &Field<float>(caster, game::kCharacterPosition);
  if (!carrying) {
    control.leash = std::max(kLeash, Distance(object, feet));
    control.closest = kCloseBy;
    control.stepping = false;
    control.turned = control.flat = control.left = false;
    control.wall = 0.0f;
    std::fill(control.stuck, control.stuck + 3, 0.0f);
    std::fill(control.sent, control.sent + 3, 0.0f);
    std::fill(control.share, control.share + 3, 1.0f);
    control.righting = !control.started;
    if (!control.started) ResetGoal(steering, caster, area, object, goal);
    memcpy(control.feet, feet, sizeof(control.feet));
  }
  float seconds = game::At<float>(game::kTickSeconds);
  for (int i = 0; i < 3; ++i) {  // Stores no movement against an obstacle.
    float step = control.sent[i] * seconds, covered = object[i] - control.last[i];
    bool blocked = std::fabs(step) > kLeastStep && covered * step < kBlocked * step * step;
    control.stuck[i] = blocked ? control.stuck[i] + seconds : 0.0f;
    float share = std::fabs(step) > kLeastStep ? std::clamp(covered / step, 0.0f, 1.0f) : 1.0f;
    control.share[i] += (share - control.share[i]) * kShareRate;
    if (control.stuck[i] > kBlockedTime) goal[i] = std::clamp(goal[i], object[i] - kPress, object[i] + kPress);
  }
  memcpy(control.last, object, sizeof(control.last));
  // Lets the caster walk up to a blocked object without pushing it aside.
  if (std::max(control.stuck[0], control.stuck[2]) > kBlockedTime)
    control.closest = std::min(control.closest, std::hypot(object[0] - feet[0], object[2] - feet[2]));
  float reach = std::max(kReach, Distance(goal, object));
  for (int i = 0; i < 3; ++i) goal[i] += feet[i] - control.feet[i];
  memcpy(control.feet, feet, sizeof(control.feet));

  auto normal = &Field<float>(steering, game::kSteeringMatrix) + 8;
  auto depth = [&](const float* point) {
    const float offset[3] = {point[0] - normal[4], point[1] - normal[5], point[2] - normal[6]};
    return Dot(offset, normal);
  };
  float side = depth(feet) < 0.0f ? -1.0f : 1.0f;
  bool flat = StaysOnPlane(control, steering, area, goal, feet);
  if (control.flat && !flat) control.left = true;
  if (!flat) control.out = control.passing = 0.0f;
  if (flat && !control.flat) control.out = std::max(depth(goal) * side, 0.0f);  // Eases onto the plane.
  control.flat = flat;
  if (control.flat) {
    PassObstacle(control, normal - 8, object, goal, side, depth(object) * side, seconds);
    float off = depth(goal) - control.out * side;
    for (int i = 0; i < 3; ++i) goal[i] -= normal[i] * off;
  }
  float x = goal[0] - feet[0], z = goal[2] - feet[2];
  float before = std::atan2(x, z);
  if (!control.rotate) {
    float distance = std::hypot(x, z);
    control.closest = std::min(control.flat ? distance : std::max(control.closest, distance), kCloseBy);
    distance = std::max(distance, control.closest);
    float direction = before + control.x / std::max(distance, kSwingRadius);
    float facing = std::sin(direction) * normal[0] + std::cos(direction) * normal[2];
    if (control.flat && std::fabs(facing) > kUpright)
      distance = std::max((control.out * side - depth(feet)) / facing, 0.0f);
    goal[0] = feet[0] + std::sin(direction) * distance;
    goal[2] = feet[2] + std::cos(direction) * distance;
    if (control.y != 0.0f) goal[1] = Raise(goal[1], object[1], feet[1] + kSightHeight, distance, control);
  } else if (control.turned) {
    TurnInSteps(control);
  }
  if (!control.rotate) {
    control.stepping = false;
    control.twist[0] = control.twist[1] = 0.0f;
  }
  float highest = std::max(std::hypot(goal[0] - feet[0], goal[2] - feet[2]), kReach) * std::tan(kSteepestUp);
  goal[1] = std::min(goal[1], feet[1] + kSightHeight + highest);
  if (!control.flat) KeepInFront(steering, area, feet, goal);
  Tether(object, goal, reach);
  Tether(feet, goal, control.leash);
  float ground = GroundBelow(object);
  if (ground < game::kNoGround) goal[1] = std::max(goal[1], ground + kUnderside + kNoHit);
  WriteGoal(steering, goal);
  if (control.flat) Field<float>(steering, game::kSteeringGoal + 8) = control.out * side;

  x = goal[0] - feet[0];
  z = goal[2] - feet[2];
  float turn = std::remainder(std::atan2(x, z) - before, 2.0f * kPi);
  bool follows = control.turned && !control.flat && !control.rotate;
  if (follows) Rotate(control.rotation, kUp, turn);  // Keeps the same side toward the caster.
  control.direction = std::atan2(x, z);
  control.carrying = true;
}

// Keeps the goal within the area's distance from the caster.
void Leash(uint8_t* steering, uint8_t* caster, float length) {
  if (length <= 0.0f) return;
  auto feet = &Field<float>(caster, game::kCharacterPosition);
  float goal[3];
  ReadGoal(steering, goal);
  const float centre[3] = {feet[0], goal[1], feet[2]};
  Tether(centre, goal, length);
  WriteGoal(steering, goal);
}

// Tracks the joins of a held piece.
void WatchJoin(Control& control, uint8_t* steering, uint8_t* body) {
  uint8_t* piece = body - game::kHeldBody;
  int state = Field<int>(piece, game::kPieceState);
  float object[3], goal[3];
  BodyPosition(body, object);
  if (!control.started) control.joining = control.failed = false;
  if (control.joining && state != game::kPieceJoining && state != game::kPieceJoined) {
    control.failed = true;
    memcpy(control.failure, object, sizeof(control.failure));
  }
  if (control.failed && Distance(object, control.failure) > kRetry) control.failed = false;
  if (state != game::kPieceHeld) {
    control.planned = false;
    std::fill(control.sent, control.sent + 3, 0.0f);
  }
  bool joining = state == game::kPieceJoining;
  if (joining && !control.joining) {
    WriteGoal(steering, object);
    ReadGoal(steering, control.grip);
    control.pending[0] = control.pending[1] = 0.0f;
  }
  control.joining = joining;
  ReadGoal(steering, goal);
  constexpr float late = 1000.0f;  // The game gives up a join that takes this long.
  if (joining && Distance(control.grip, goal) > kLetGo) Field<float>(piece, game::kPieceStateTime) = late;
}

// Spreads the movement of a heavy object over time.
void Weigh(Control& control, uint8_t* steering, uint8_t* body, float seconds) {
  float goal[3], object[4] = {};
  ReadGoal(steering, goal);
  BodyPosition(body, object);
  bool still = Distance(object, control.place) < kLeastStep;
  bool caught = control.snapped || (still && Distance(goal, object) > kBlockedLead);
  memcpy(control.place, object, sizeof(control.place));
  for (float stuck : control.stuck) caught |= stuck > kBlockedTime;
  if (!control.started || control.rotate != control.rotated) control.pending[0] = control.pending[1] = 0.0f;
  control.rotated = control.rotate;
  control.snapped = false;
  float time = orbit::Current().leviosaWeight * kWeightTime;
  if (control.rotate) time = 0.0f;  // Stops turning together with the mouse.
  float share = time > 0.0f ? 1.0f - std::exp(-seconds / time) : 1.0f;
  float* moves[2] = {&control.x, &control.y};
  for (int i = 0; i < 2; ++i) {
    float& pending = control.pending[i];
    if (caught && pending * *moves[i] <= 0.0f) pending = 0.0f;  // An obstacle takes the momentum.
    pending += *moves[i];
    *moves[i] = pending * share;
    pending -= *moves[i];
  }
}

// Runs with the game's steering of a held object.
void __fastcall OnSteer(uint8_t* steering, uint8_t* caster, uint8_t* body, uint8_t* area, float* push, float scale) {
  auto steer = Game<SteerFn>(game::kSteer);
  Control* control = ControlOf(caster);
  auto pad = Field<uint8_t*>(caster, game::kCharacterPad);
  uint8_t* state = pad ? *reinterpret_cast<uint8_t**>(pad) : nullptr;
  bool carrying = control && control->carrying;
  if (control) control->carrying = false;
  if (!control || !control->active || !state) return steer(steering, caster, body, area, push, scale);

  bool open = Open(area);
  auto goal = &Field<float>(steering, game::kSteeringGoal);
  const float saved[3] = {goal[0], goal[1], goal[2]};
  uint8_t copy[game::kAreaBytes];
  memcpy(copy, area, sizeof(copy));
  Field<float>(copy, game::kAreaLeash) = 0.0f;
  if (open) {  // Leaves out the limits of the area.
    Field<int>(copy, game::kAreaShape) = game::kAreaWall;
    Field<uint16_t>(copy, game::kAreaFlags) = 0;
  }

  // Hides the walking stick from this call.
  uint8_t* stick = state + game::kPadStick;
  const uint8_t still[6] = {kStickCentre, kStickCentre};
  uint8_t savedStick[6];
  memcpy(savedStick, stick, sizeof(savedStick));
  uint8_t savedFlags = pad[game::kPadFlags];
  auto& mode = Field<uint16_t>(steering, game::kSteeringMode);
  uint16_t savedMode = mode;
  memcpy(stick, still, sizeof(still));
  if (control->mouse) pad[game::kPadFlags] &= ~game::kPadFollowsCursor;
  mode |= game::kSteeringKeepsGoal;
  steer(steering, caster, body, copy, push, scale);
  mode = savedMode;
  memcpy(stick, savedStick, sizeof(savedStick));
  pad[game::kPadFlags] = savedFlags;

  if (steering[game::kSteeringFlags] & game::kSteeringPaused) {
    control->x = control->y = control->pending[0] = control->pending[1] = 0.0f;
    return;
  }
  // Undoes the pull of the goal toward the object.
  goal[0] = saved[0];
  if (open || Wall(area)) goal[1] = saved[1];
  if (open || !Wall(area)) goal[2] = saved[2];
  auto velocity = &Field<float>(steering, game::kSteeringVelocity);
  std::fill(velocity, velocity + 3, 0.0f);
  Weigh(*control, steering, body, game::At<float>(game::kTickSeconds));
  if (open) {
    CarryObject(*control, steering, caster, body, area, carrying);
  } else {
    if (carrying) KeepInside(steering, area);
    if (control->x != 0.0f || control->y != 0.0f) MoveGoal(*control, steering, body, area);
    Leash(steering, caster, Field<float>(area, game::kAreaLeash));
  }
  WatchJoin(*control, steering, body);
  control->started = true;
  control->x = control->y = 0.0f;
}

// Turns a standing caster to a carried object.
void FaceObject(const Control& control, uint8_t* caster, float seconds) {
  if (WalkingSpeed(caster) > 0.0f) return;
  auto& heading = Field<uint16_t>(caster, game::kCharacterHeading);
  auto wanted = static_cast<uint16_t>(std::lround(control.direction * 32768.0f / kPi));
  auto gap = static_cast<int16_t>(wanted - heading);
  heading = static_cast<uint16_t>(heading + std::lround(gap * (1.0f - std::exp(-kFaceRate * seconds))));
}

// Keeps the goal of a carried object from stopping at the edge of its area.
void __fastcall OnMoveGoal(uint8_t* steering, float seconds, uint8_t* area) {
  auto move = Game<MoveGoalFn>(game::kMoveGoal);
  Control* control = SteeredBy(steering);
  if (!control || !control->active || !control->carrying) return move(steering, seconds, area);
  uint8_t copy[game::kAreaBytes];
  memcpy(copy, area, sizeof(copy));
  Field<int>(copy, game::kAreaShape) = game::kAreaNoShape;
  Field<uint16_t>(copy, game::kAreaFlags) = 0;
  move(steering, seconds, copy);
  FaceObject(*control, steering - game::kCharacterSteering, seconds);
}

// Reads the matrix of a piece from its entry in a list.
bool PieceMatrix(uint8_t* entry, float* out) {
  auto object = Field<uint8_t*>(entry, game::kEntryObject);
  void* model = object ? Field<void*>(object, game::kObjectModel) : nullptr;
  if (!model) return false;
  reinterpret_cast<ObjectMatrixFn>(Field<void**>(model, 0)[game::kModelMatrixSlot])(model, out);
  return true;
}

uint8_t* FirstEntry(uint8_t* parts) { return parts ? Field<uint8_t*>(parts, game::kEntryFirst) : nullptr; }

uint8_t* Pieces(uint8_t* gizmo) {
  return FirstEntry(reinterpret_cast<PartsFn>(Field<void**>(gizmo, 0)[game::kGizmoPartsSlot])(gizmo));
}

// Checks two lists of joints for a pair close to each other.
bool JointsMeet(float* const* mine, const float* matrix, float* const* theirs, int limit, const float* other,
                float range) {
  auto place = [](const float* joint, const float* m, float* out) {
    for (int i = 0; i < 3; ++i) out[i] = joint[0] * m[i] + joint[1] * m[4 + i] + joint[2] * m[8 + i] + m[12 + i];
  };
  for (int i = 0; i < game::kPieceJointLimit && mine[i]; ++i) {
    float a[3], b[3];
    place(mine[i], matrix, a);
    for (int k = 0; k < limit && theirs[k]; ++k) {
      place(theirs[k], other, b);
      if (Distance(a, b) < range) return true;
    }
  }
  return false;
}

// Tells whether a piece is close to a place it fits.
bool NearJoin(uint8_t* gizmo, uint8_t* piece, float range) {
  float position[3];
  BodyPosition(piece + game::kHeldBody, position);
  bool home = (Flags(gizmo) & (game::kGizmoSnaps | game::kGizmoLocks)) != 0;
  if (home && Distance(position, &Field<float>(piece, game::kPieceHome)) < range) return true;

  auto upper = &Field<float*>(piece, game::kPieceUpperJoints);
  auto lower = &Field<float*>(piece, game::kPieceLowerJoints);
  if (!upper[0] && !lower[0]) return false;
  uint8_t* own = Pieces(gizmo);
  while (own && Field<uint8_t*>(own, game::kEntryPiece) != piece) own = Field<uint8_t*>(own, game::kEntryNext);
  float matrix[16], other[16];
  if (!own || !PieceMatrix(own, matrix)) return false;
  for (auto entry = Pieces(gizmo); entry; entry = Field<uint8_t*>(entry, game::kEntryNext)) {
    auto part = Field<uint8_t*>(entry, game::kEntryPiece);
    if (!part || entry == own || !PieceMatrix(entry, other)) continue;
    auto above = &Field<float*>(part, game::kPieceUpperJoints), below = &Field<float*>(part, game::kPieceLowerJoints);
    if (JointsMeet(lower, matrix, above, game::kPieceJointLimit, other, range)) return true;
    if (JointsMeet(upper, matrix, below, game::kPieceJointLimit, other, range)) return true;
  }
  auto entry = FirstEntry(Field<uint8_t*>(gizmo, game::kGizmoStructure));
  for (; entry; entry = Field<uint8_t*>(entry, game::kEntryNext)) {
    auto part = Field<uint8_t*>(entry, game::kEntryPiece);
    if (!part || !PieceMatrix(entry, other)) continue;
    auto joints = &Field<float*>(part, game::kPieceStructureJoints);
    if (JointsMeet(lower, matrix, joints, game::kStructureJointLimit, other, range)) return true;
  }
  return false;
}

// Works out how fast a carried object turns.
int64_t __fastcall OnTurn(uint8_t* steering, uint8_t* body, uint8_t* area, float* spin, float seconds,
                          const float* rotation) {
  int64_t result = Game<TurnFn>(game::kTurn)(steering, body, area, spin, seconds, rotation);
  Control* control = SteeredBy(steering);
  if (!control) return result;
  if (!control->carrying) control->posed = false;
  auto rigid = Field<uint8_t*>(body, game::kBodyRigid);
  uint8_t* motion = Motion(body);
  if (!control->active || !control->carrying || !motion || seconds <= 0.0f) {
    control->turned = false;
    return result;
  }
  if (control->rotate) control->posed = true;
  // The game's spin grows with the angle left to turn.
  float left = std::sqrt(Dot(spin, spin)) / (game::At<float>(game::kTurnStrength) * seconds);
  if (control->rotate || left < kUpright) control->righting = false;
  // The game lines a piece up with the place it fits.
  bool fits = !control->rotate && ((control->flat && !control->posed) ||
                                   NearJoin(area - game::kGizmoArea, body - game::kHeldBody,
                                            control->posed ? kPosedJoinRange : kJoinRange));
  if (control->righting || fits) {
    control->turned = false;
    return result;
  }
  float current[4];
  Game<RotationFn>(game::kMatrixRotation)(&Field<float>(rigid, game::kRigidMatrix), current);
  if (!control->turned) memcpy(control->rotation, current, sizeof(current));
  control->turned = true;

  const float back[4] = {-current[0], -current[1], -current[2], current[3]};
  float gap[4];
  Multiply(control->rotation, back, gap);
  float size = std::sqrt(Dot(gap, gap)), side = gap[3] < 0.0f ? -1.0f : 1.0f;
  float angle = 2.0f * std::atan2(size, std::fabs(gap[3]));
  float axis[3] = {};
  if (size > 1e-6f)
    for (int i = 0; i < 3; ++i) axis[i] = gap[i] * side / size;
  control->lag = angle;
  if (angle > kMaxTwist) {
    angle = kMaxTwist;
    if (!control->rotate) {
      memcpy(control->rotation, current, sizeof(current));
      Rotate(control->rotation, axis, angle);
    }
  }
  float rate = std::min(kFollowRate, kMaxStep / seconds);
  auto turning = &Field<float>(motion, game::kMotionSpin);
  for (int i = 0; i < 3; ++i) {
    turning[i] = 0.0f;
    spin[i] = axis[i] * angle * rate;
  }
  return result;
}

// Works out how fast a held object moves to its goal.
void __fastcall OnPull(uint8_t* steering, uint8_t* body, uint8_t* area, float* force, float* pull, float seconds,
                       void* world) {
  Game<PullFn>(game::kPull)(steering, body, area, force, pull, seconds, world);
  moving = {};
  Control* control = SteeredBy(steering);
  if (!control || !control->active || seconds <= 0.0f || !Motion(body)) return;
  if (steering[game::kSteeringFlags] & game::kSteeringPaused) return;
  bool planned = control->planned;
  control->planned = false;
  moving.steering = steering;
  moving.body = body;
  moving.seconds = seconds;
  if (uint8_t* physics = Game<PhysicsFn>(game::kWorldPhysics)(world))
    moving.lift = -Field<float>(physics, game::kPhysicsGravity) * seconds;
  float goal[3], position[3];
  ReadGoal(steering, goal);
  BodyPosition(body, position);
  float rate = std::min(kFollowRate, kMaxStep / seconds);
  for (int i = 0; i < 3; ++i) {
    if (planned && control->stuck[i] <= 0.0f) position[i] += control->next[i] * seconds;
    moving.velocity[i] = (goal[i] - position[i]) * rate;
  }
  bool lifts = (Field<uint16_t>(steering, game::kSteeringMode) & game::kSteeringLiftsFirst) != 0 &&
               Field<float>(area, game::kAreaBase) > position[1];
  if (lifts && !control->carrying) moving.velocity[0] = moving.velocity[2] = 0.0f;
  control->limit = std::min(control->limit + kAcceleration * seconds, kTopSpeed);
  float speed = std::sqrt(Dot(moving.velocity, moving.velocity));
  if (speed > control->limit)
    for (float& part : moving.velocity) part *= control->limit / speed;
  // Moves one tick late to let the camera know the way.
  float next[3];
  memcpy(next, moving.velocity, sizeof(next));
  if (planned) memcpy(moving.velocity, control->next, sizeof(moving.velocity));
  memcpy(control->next, next, sizeof(control->next));

  for (int i = 0; i < 3; ++i) control->moved[i] = control->aimed ? goal[i] - control->goal[i] : 0.0f;
  memcpy(control->goal, goal, sizeof(control->goal));
  control->aimed = true;
  control->free = std::max(control->free - seconds, 0.0f);
}

// Sets the velocity of a held object in place of the game's force.
int64_t __fastcall OnApplyForce(uint8_t* object, float* force, float* point) {
  if (!moving.body) return Game<ApplyForceFn>(game::kApplyForce)(object, force, point);
  Game<WakeFn>(game::kWake)(Field<uint8_t*>(moving.body, game::kBodyRigid));
  auto velocity = &Field<float>(Motion(moving.body), game::kMotionVelocity);
  memcpy(velocity, moving.velocity, sizeof(moving.velocity));
  velocity[1] += moving.lift;
  if (Control* control = SteeredBy(moving.steering)) {
    control->planned = true;
    memcpy(control->sent, moving.velocity, sizeof(control->sent));
  }
  return 0;
}

// Eases a joining piece into place in place of the game's spring.
int64_t __fastcall OnJoinForce(uint8_t* object, float* force, float* point) {
  uint8_t* body = moving.body;
  bool mine = body && object && Field<uint8_t*>(body, game::kBodyRigid) == ObjectRigid(object);
  Control* control = mine ? SteeredBy(moving.steering) : nullptr;
  if (!control || !control->active) return Game<ApplyForceFn>(game::kApplyForce)(object, force, point);
  uint8_t* piece = body - game::kHeldBody;
  float matrix[16];
  void* model = Field<void*>(object, game::kObjectModel);
  reinterpret_cast<ObjectMatrixFn>(Field<void**>(model, 0)[game::kModelMatrixSlot])(model, matrix);
  auto joint = &Field<float>(piece, game::kPieceJoinPoint), target = &Field<float>(piece, game::kPieceJoinTarget);
  Game<WakeFn>(game::kWake)(Field<uint8_t*>(body, game::kBodyRigid));
  auto velocity = &Field<float>(Motion(body), game::kMotionVelocity);
  float rate = std::min(kJoinRate, kMaxStep / moving.seconds);
  for (int i = 0; i < 3; ++i) {
    float at = joint[0] * matrix[i] + joint[1] * matrix[4 + i] + joint[2] * matrix[8 + i] + matrix[12 + i];
    velocity[i] = (target[i] - at) * rate;
  }
  velocity[1] += moving.lift;
  return 0;
}

// Skips the game's drag on an object that already has its speed.
void __fastcall OnDrag(uint8_t* steering, uint8_t* body) {
  if (moving.body != body) Game<DragFn>(game::kDrag)(steering, body);
}

// Tells whether the player moves the goal away from a target.
bool PullsAway(Control& control, const float* object, const float* target, float seconds) {
  const float way[3] = {target[0] - object[0], target[1] - object[1], target[2] - object[2]};
  float step = std::sqrt(Dot(control.moved, control.moved)), distance = std::sqrt(Dot(way, way));
  bool toward = step < distance && Dot(control.moved, way) > kToward * step * distance;
  if (step > kPullAway * seconds && !toward) control.free = kPullAwayTime;
  return control.free > 0.0f;
}

// Moves a held piece into place in place of the game's weaker pull.
float __fastcall OnSnap(uint8_t* gizmo, uint8_t* entry, float* force, int64_t unused, void* world) {
  auto piece = Field<uint8_t*>(entry, game::kEntryPiece);
  bool held = piece && moving.body == piece + game::kHeldBody &&
              Field<int>(piece, game::kPieceState) == game::kPieceHeld;
  Control* control = held ? SteeredBy(moving.steering) : nullptr;
  if (!control) return Game<SnapFn>(game::kSnap)(gizmo, entry, force, unused, world);

  std::fill(force, force + 3, 0.0f);
  const float target[3] = {Field<float>(piece, game::kPieceHome), Field<float>(piece, game::kPieceHome + 4),
                           Field<float>(piece, game::kPieceHome + 8)};
  float object[3];
  BodyPosition(moving.body, object);
  bool ready = Field<float>(moving.steering, game::kSteeringStrength) >= 1.0f;
  if (!ready || control->rotate || PullsAway(*control, object, target, moving.seconds)) return 0.0f;
  auto velocity = &Field<float>(Motion(moving.body), game::kMotionVelocity);
  float rate = std::min(kSnapRate, kMaxStep / moving.seconds);
  for (int i = 0; i < 3; ++i) velocity[i] = control->next[i] = (target[i] - object[i]) * rate;
  velocity[1] += moving.lift;
  auto goal = &Field<float>(moving.steering, game::kSteeringGoal);
  int kept = Wall(gizmo + game::kGizmoArea) ? 2 : 1;
  float own = goal[kept];
  WriteGoal(moving.steering, target);
  control->snapped = true;
  if (!control->carrying) goal[kept] = own;  // The area sets this axis.
  ReadGoal(moving.steering, control->goal);
  return 0.0f;
}

// Lets a character walk during the spell.
int64_t __fastcall OnState(uint8_t* character) {
  if (WalkingSpeed(character) > 0.0f) return 0;
  return Game<StateFn>(game::kLevitateUpdate)(character);
}

// Picks a walk with the wand held up.
int16_t PickWalk(uint8_t* character, float speed) {
  auto data = Field<uint8_t*>(character, game::kCharacterData);
  auto info = Field<uint8_t*>(data, game::kDataInfo);
  auto speeds = &Field<float>(info, game::kInfoSpeeds);  // Tiptoe, walk and run.
  bool tiptoes = (Field<uint32_t>(info, game::kInfoFlags) & game::kInfoNoTiptoe) == 0;
  int pace = tiptoes && speed <= (speeds[0] + speeds[1]) * 0.5f ? 0 : speed <= (speeds[1] + speeds[2]) * 0.5f ? 1 : 2;
  auto has = Game<HasAnimationFn>(game::kHasAnimation);
  void* animations = Field<void*>(character, game::kCharacterAnimations);
  int raised = game::kRaisedWandWalks[pace];
  return has(animations, raised) ? static_cast<int16_t>(raised)
                                 : Field<int16_t>(character, game::kCharacterWalks + 2 * pace);
}

// Plays a walk instead of the spell's pose.
void __fastcall OnChoosePad(uint8_t* character, uint8_t** pad, int64_t unused) {
  Game<ChoosePadFn>(game::kChoosePad)(character, pad, unused);
  Control* control = ControlOf(character);
  if (!control) return;
  auto& pose = Field<int16_t>(character, game::kCharacterPose);
  auto wanted = Field<uint8_t*>(character, game::kCharacterPad);
  float speed = WalkingSpeed(character) > 0.0f ? Field<float>(wanted, game::kPadSpeed) : 0.0f;
  if (!Levitating(character)) {
    control->walking = control->started = control->carrying = false;
    control->posed = control->aimed = false;
    control->limit = 0.0f;
  } else if (speed > 0.0f) {
    if (!control->walking) control->pose = pose;
    control->walking = true;
    pose = PickWalk(character, speed);  // The spell checks its button only during its pose.
  } else if (control->walking) {
    control->walking = false;
    pose = control->pose;
  }
}

// Keeps the target when something blocks the caster's sight.
int64_t __fastcall OnKeepTarget(uint8_t* character, int kind, uint8_t* gizmo, char flags, int piece) {
  auto keep = Game<TargetFn>(game::kSetTarget);
  Control* control = ControlOf(character);
  if (!control || !control->active) return keep(character, kind, gizmo, flags, piece);
  auto& rules = Field<uint32_t>(gizmo, game::kGizmoFlags);
  uint32_t saved = rules;
  rules &= ~game::kGizmoNeedsSight;
  int64_t result = keep(character, kind, gizmo, flags, piece);
  rules = saved;
  return result;
}

bool Outside(uint8_t* gizmo, uint8_t* entry) {
  return Game<PieceOutsideFn>(game::kPieceOutside)(gizmo, entry) != 0;
}

// Starts a join only when the player does not move the piece away.
void __fastcall OnStartJoin(uint8_t* gizmo, uint8_t* entry, float* joint, uint8_t* other, float* otherJoint,
                            void* world) {
  auto piece = Field<uint8_t*>(entry, game::kEntryPiece);
  bool held = Field<int>(piece, game::kPieceState) == game::kPieceHeld;
  for (int player = 0; held && player < 2; ++player) {
    auto character = game::At<uint8_t*>(game::kPlayers + 8 * player);
    const Control& control = controls[player];
    if (!character || !control.active || !Levitating(character)) continue;
    if (Field<uint8_t*>(character, game::kCharacterHeld) != piece) continue;
    float speed = std::sqrt(Dot(control.moved, control.moved)) / std::max(game::At<float>(game::kTickSeconds), 0.001f);
    if (control.rotate || control.failed || speed > kPullAway) return;
  }
  Game<StartJoinFn>(game::kStartJoin)(gizmo, entry, joint, other, otherJoint, world);
}

// Lets the game bring back only the pieces that fell out of reach.
int64_t __fastcall OnPieceOutside(uint8_t* gizmo, uint8_t* entry) {
  if (!Outside(gizmo, entry)) return 0;
  float matrix[16];
  if (orbit::Current().leviosaCollision || !PieceMatrix(entry, matrix)) return 1;
  float lowest = Field<float>(gizmo, game::kGizmoPosition + 4);
  for (int player = 0; player < 2; ++player)
    if (auto character = game::At<uint8_t*>(game::kPlayers + 8 * player))
      lowest = std::min(lowest, Field<float>(character, game::kCharacterPosition + 4));
  return matrix[13] < lowest - kLostDepth;
}

// Finds a piece left outside its area when no area is in range.
uint8_t* __fastcall OnFindGizmo(uint8_t* manager, uint8_t* character) {
  auto found = Game<FindGizmoFn>(game::kFindGizmo)(manager, character);
  if (found || orbit::Current().leviosaCollision || !ControlOf(character)) return found;
  float nearest = kPickUpRange;
  auto node = Field<uint8_t*>(manager, game::kGizmoList);
  for (; node; node = Field<uint8_t*>(node, 0)) {
    uint8_t* gizmo = node - game::kGizmoNode;
    bool active = (gizmo[game::kGizmoState] & game::kGizmoActive) == game::kGizmoActive;
    if (!active || !Open(gizmo + game::kGizmoArea)) continue;
    uint8_t* entry = Game<FindPieceFn>(game::kFindPiece)(gizmo, character);
    float matrix[16];
    if (!entry || !Outside(gizmo, entry) || !PieceMatrix(entry, matrix)) continue;
    float distance = Distance(matrix + 12, &Field<float>(character, game::kCharacterPosition));
    if (distance >= nearest) continue;
    nearest = distance;
    found = gizmo;
  }
  return found;
}

}  // namespace

bool Position(uint8_t* character, float seconds, float* out) {
  if (!Levitating(character)) return false;
  uint8_t* body = Field<uint8_t*>(character, game::kCharacterHeld) + game::kHeldBody;
  BodyPosition(body, out);
  uint8_t* motion = Motion(body);
  Control* control = ControlOf(character);
  bool planned = control && control->planned;
  const float* velocity = planned ? control->next : motion ? &Field<float>(motion, game::kMotionVelocity) : nullptr;
  for (int i = 0; velocity && i < 3; ++i)
    if (!planned || control->stuck[i] <= 0.0f) out[i] += velocity[i] * seconds * (planned ? control->share[i] : 1.0f);
  return true;
}

void BeginFrame() {
  for (Control& control : controls) {
    control.active = false;
    control.x = control.y = 0.0f;
  }
}

void Steer(int player, float yaw, bool mouse, bool rotate) {
  Control& control = controls[player];
  control.active = true;
  control.mouse = mouse;
  control.rotate = rotate;
  control.yaw = yaw;
}

void Move(int player, float right, float up) {
  Control& control = controls[player];
  control.x += right;
  control.y += up;
}

bool Carried(int player) { return controls[player].carrying; }

bool Install() {
  auto call = [](uintptr_t site, uintptr_t function, auto detour) {
    return hook::Call(game::Base() + site, game::Base() + function, reinterpret_cast<void*>(detour));
  };
  bool ok = call(game::kSteerCall, game::kSteer, OnSteer);
  ok &= call(game::kMoveGoalCall, game::kMoveGoal, OnMoveGoal);
  ok &= call(game::kPullCall, game::kPull, OnPull);
  ok &= call(game::kTurnCall, game::kTurn, OnTurn);
  ok &= call(game::kApplyForceCall, game::kApplyForce, OnApplyForce);
  ok &= call(game::kJoinForceCall, game::kApplyForce, OnJoinForce);
  ok &= call(game::kDragCall, game::kDrag, OnDrag);
  ok &= call(game::kSnapCall, game::kSnap, OnSnap);
  ok &= call(game::kChoosePadCall, game::kChoosePad, OnChoosePad);
  ok &= call(game::kSetTargetCall, game::kSetTarget, OnKeepTarget);
  for (uintptr_t site : game::kStartJoinCalls) ok &= call(site, game::kStartJoin, OnStartJoin);
  for (uintptr_t site : game::kPieceOutsideCalls) ok &= call(site, game::kPieceOutside, OnPieceOutside);
  ok &= call(game::kFindGizmoCall, game::kFindGizmo, OnFindGizmo);
  ok &= hook::Pointer(game::Base() + game::kLevitateUpdateSlot, game::Base() + game::kLevitateUpdate,
                      reinterpret_cast<void*>(OnState));
  return ok;
}

}  // namespace held
