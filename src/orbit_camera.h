#pragma once

namespace orbit {

struct Settings {
  bool orbit = true;          // Enables the orbit camera.
  bool startEnabled = true;   // Starts the game with the orbit on.
  float distance = 2.5f;      // Distance from the character in world units.
  bool collision = true;
  bool mouseLook = true;
  bool hideCursor = true;  // Hides the cursor during play.
  float mouseSensitivity = 1.0f;
  float gamepadSensitivity = 1.0f;
  float leviosaSensitivity = 0.5f;  // Speed of an object held with Leviosa.
  float leviosaWeight = 0.5f;       // Weight of that object.
  bool leviosaCollision = true;     // Keeps held objects inside their area.
  bool invertY = false;
  float ease = 0.6f;  // Blend time in seconds.
  bool skipCutscenes = true;
  bool depthOfField = false;  // Allows the game's depth of field.
  bool alwaysSplit = false;   // Stops a dynamic split from merging.
  int splitMode = 1;          // 0 dynamic, 1 side by side, 2 top and bottom
  bool keepSplit = true;      // Stops the game from turning split-screen off.
  bool splitFreecam = false;  // Allows the freecam in split-screen.
};

// Installs the camera hooks with a callback for each frame.
bool Install(const Settings& settings, void (*tick)());

// Returns the current settings.
const Settings& Current();

// Replaces the current settings.
void Reload(const Settings& settings);

}  // namespace orbit
