#pragma once

#include <windows.h>

#include <cstdint>

namespace game {

// Every address is relative to the base of harry1.exe.
constexpr DWORD kTimeDateStamp = 1727703410;  // PE timestamp of the supported build.

// The game updates its main camera once per level tick.
constexpr uintptr_t kCameraUpdateCall = 0x2E4BC1;  // call GameCamera_Update
constexpr uintptr_t kCameraUpdate = 0x2F5A40;

// Fields of the GameCamera struct.
constexpr uintptr_t kMainCamera = 0x141BB98;  // GameCamera*
constexpr int kCameraMatrix = 0xB8;           // Row-major world matrix.
constexpr int kCameraPosition = 0x11C;        // float[3]
constexpr int kCameraTarget = 0x134;          // float[3] look-at point
constexpr int kCameraYaw = 0x214;             // 65536 units per turn
constexpr int kCameraMode = 0x22C;            // byte
constexpr uint8_t kCameraModeDisplay = 7;     // Frames a hub display such as the film screen.

// The hub keeps its displays in one shop object.
constexpr uintptr_t kWorld = 0x1420130;  // World*
constexpr int kWorldShop = 28200;        // Shop*
constexpr int kShopCurrent = 16;         // display on the screen
constexpr int kShopLevelSelect = 80;     // bulletin board display

// The game object holds the viewports.
constexpr uintptr_t kGameObject = 0x1449D30;
constexpr int kViewports = 9472;
constexpr uintptr_t kSplitScreen = 0x418B20;  // char (viewports*)

// The renderer keeps its own copy of the camera.
constexpr uintptr_t kNuCamera = 0x141BBC0;    // float[16]*
constexpr uintptr_t kNuCameraSet = 0x4BC760;  // (context, camera, 0)
constexpr uintptr_t kNuCameraContext = 0x1566040;

// Each player has a split-screen camera.
constexpr uintptr_t kSplitUpdate = 0x2F7DF0;  // (camera, character, mainCamera, otherCamera)
constexpr uintptr_t kSplitUpdateCalls[] = {0x2E4BF0, 0x2E4C24};

// A dynamic split merges when the players are close.
constexpr uintptr_t kSplitDistanceCall = 0x43D997;  // call MeasureSplitDistance
constexpr uintptr_t kSplitDistance = 0x4825B0;
constexpr int kViewportCount = 5924;                         // int number of viewports
constexpr int kViewportSplitMode = 5948;                     // 0 dynamic, 1 side by side, 2 top and bottom
constexpr int kViewportDistance = 5968;                      // float distance between the players
constexpr uintptr_t kDynamicSplit = 0x1394584;               // int flag for levels with a dynamic split
constexpr int kViewportMode = 5944;                          // 2 split-screen on, 3 split-screen off
constexpr uintptr_t kCoopMode = 0x46A160;                    // (viewports, mode, players)
constexpr uintptr_t kCoopOffCalls[] = {0x23A2EE, 0x2E604A};  // SplitCoopDeactivate command, area load
constexpr uintptr_t kPlayerCount = 0x1419BA0;                // int

constexpr uintptr_t kPlayers = 0x1419800;  // Character* for each player
constexpr int kCharacterFlags = 8;         // 0x200 marks a human player.
constexpr int kCharacterPosition = 0x44;   // float[3]
constexpr int kCharacterPlayer = 13;       // byte player index
constexpr int kCharacterPad = 0x11F8;      // GamePad*

// The pad table has 64 entries.
constexpr uintptr_t kGamePads = 0x141B760;  // GamePad (*)[64]
constexpr int kPadSize = 104;
constexpr int kPadCount = 64;

// The remap table turns a pad index into a device slot.
constexpr int kPadRecord = 0;               // GamePadRecord*
constexpr int kGameRecords = 7336;          // GamePadRecord*[] in the game object
constexpr int kGameRecordCount = 5896;      // int in the game object
constexpr int kRecordIndex = 0;             // int pad index
constexpr uintptr_t kPadRemap = 0x13F452C;  // {slot, player, flags} for each pad index
constexpr int kPadRemapSize = 12;
constexpr uintptr_t kPadDirectMap = 0x1705E20;  // int flag for skipping the remap table
constexpr int kPadSlots = 4;                    // Higher slots are keyboards.

// The device manager holds one device for each pad slot.
constexpr uintptr_t kDeviceManager = 0x1438640;  // DeviceManager*
constexpr int kDeviceList = 40;                  // Device*[4]
constexpr int kDeviceDefault = 88;               // Device* used instead of slot 0
constexpr int kKeyboardDevice = 16;              // Keyboard* with key states at +8
constexpr int kKeyboardPressed = 520;            // byte[256] keys pressed this frame
constexpr int kMouseDevice = 24;                 // Mouse*

// Fields of a device object.
constexpr int kDeviceTypeSlot = 1;  // Virtual function that returns 1 for an XInput pad.
constexpr int kDeviceRightX = 20;   // float from -1 to 1
constexpr int kDeviceRightY = 24;
constexpr int kDeviceButtons = 60;      // One byte per button.
constexpr int kDeviceConnected = 764;   // byte
constexpr int kDeviceAxes = 772;        // float[]
constexpr int kDeviceXInputSlot = 824;  // int

// The input manager stores the key bindings of each slot.
constexpr uintptr_t kInputManager = 0x1419610;  // InputManager*
constexpr int kMappingEntries = 21;
constexpr int kMappingSize = 92;
constexpr int kLiveMappings = 8;           // + kMappingSize * slot
constexpr int kEditMappings = 744;         // + kMappingSize * player
constexpr int kInputMouseIdle = 2944;      // float seconds since the mouse moved
constexpr int kInputPrimaryPlayer = 2959;  // char player on the first keyboard
constexpr int kInputMenuMode = 2960;       // byte flag for an open menu

constexpr uintptr_t kMenuSelected = 0x138D9FB;  // byte flag for a selected menu option
constexpr uintptr_t kMenuWasSelected = 0x138DA5C;  // the same flag from the last frame
constexpr uintptr_t kMenuReset = 0x430360;
constexpr uintptr_t kDoorMenuResetCall = 0x21253A;

// The options menu adds its rows every frame.
constexpr uintptr_t kMenuAddRow = 0x2DB70;  // (menu, text)
constexpr int kMenuSelectedRow = 52;        // int
constexpr int kMenuLeft = 92;               // int flag for a left press
constexpr int kMenuRight = 96;              // int flag for a right press
constexpr int kMenuRowsDrawn = 144;         // int rows added this frame
constexpr uintptr_t kOptionsControlRowCall = 0x2412B4;
constexpr uintptr_t kOptionsInput = 0x23F780;       // (menu)
constexpr uintptr_t kOptionsInputSlot = 0x1063898;  // The options entry in the game's menu table.
constexpr uintptr_t kOptionsDefaults = 0x2ECEF0;    // (settings)
constexpr uintptr_t kOptionsDefaultsCall = 0x283212;

// Entries of a key mapping.
constexpr int kEntrySwitch = 4;
constexpr int kEntryJump = 6;
constexpr int kEntryAction = 7;
constexpr int kEntryPreviousCharacter = 10;
constexpr int kEntryNextCharacter = 11;

// The game keeps a table of default bindings for each keyboard slot.
constexpr uintptr_t kKeyboardDefaults = 0x13F4670;  // + kKeyboardDefaultsSize * (slot - 4)
constexpr int kKeyboardDefaultsSize = 96;
constexpr uintptr_t kKeyboardPoll = 0x537960;  // (manager, slot, out)
constexpr uintptr_t kKeyboardPollCall = 0x52ED3F;

// Fields of the Control Setup screen.
constexpr uintptr_t kControlScreen = 0x13F47F0;
constexpr int kScreenRowCount = 3552;
constexpr int kScreenCursor = 3556;
constexpr int kScreenRows = 3560;   // Row*
constexpr int kScreenState = 3632;  // 0 browsing, 1 capturing a binding
constexpr int kScreenDelay = 3636;
constexpr int kScreenDelayReset = 3640;
constexpr int kScreenSlots = 3684;               // int16[2] device slot of each player
constexpr int kScreenPlayer = 3697;              // char selected player
constexpr int kScreenWarning = 3705;             // byte flag for a missing binding
constexpr uintptr_t kControlRows = 0x13F56C0;    // The game's own rows.
constexpr uintptr_t kControlLabels = 0x1485CB0;  // const char*[47]
constexpr uintptr_t kControlInit = 0x52E580;     // Sets up the labels and rows.
constexpr uintptr_t kControlInitCall = 0x2A62C3;
constexpr uintptr_t kBindingCapture = 0x5417C0;  // (manager, slot mask, mode, out) -> slot or -1
constexpr uintptr_t kBindingCaptureCall = 0x533FA3;
constexpr uintptr_t kBindingName = 0x4E4390;  // (manager, slot, entry, out, player, parenthesised)
constexpr uintptr_t kBindingNameCalls[] = {0x53DCFA, 0x53DE0F};
constexpr uintptr_t kMappingDefaults = 0x4A7B10;  // (dst, defaults, flag)
constexpr uintptr_t kMappingDefaultsCall = 0x5343A4;
constexpr uintptr_t kMappingLoad = 0x541280;  // (manager, slot, player)
constexpr uintptr_t kMappingLoadCalls[] = {0x4DC50C, 0x5342E2};
constexpr uintptr_t kMappingApply = 0x55C1B0;  // (manager, slot, player)
constexpr uintptr_t kMappingApplyCall = 0x53396A;
constexpr uintptr_t kMappingHash = 0x4BA7F0;  // (manager)
constexpr uintptr_t kMappingHashCalls[] = {0x533840, 0x55BB13};
constexpr uintptr_t kBindingsRequired = 0x4B5CB0;  // (screen)
constexpr uintptr_t kBindingsRequiredCalls[] = {0x533F46, 0x534191, 0x53444F, 0x55BBC5};

// The line test shortens a ray to its first hit.
constexpr uintptr_t kRayTest = 0x4222C0;

// Render-to-texture windows share one atlas.
constexpr uintptr_t kWindowList = 0x1543E10;  // Window*
constexpr uintptr_t kWindowPool = 0x1543E80;  // Window[16]
constexpr int kWindowSize = 320;
constexpr int kWindowCount = 16;
constexpr int kWindowNominalW = 40;  // int creation size
constexpr int kWindowNominalH = 44;
constexpr int kWindowCurrentW = 56;  // int requested size
constexpr int kWindowCurrentH = 60;
constexpr uintptr_t kAtlasRepack = 0x52E900;  // Packs the live windows every frame.
constexpr uintptr_t kAtlasRepackCall = 0x2E4FD8;
constexpr uintptr_t kAtlasPack = 0x52E750;  // (packer, count, rects, atlasW, atlasH, flag)
constexpr uintptr_t kAtlasPackCall = 0x52EBC6;
constexpr uintptr_t kAtlasPlace = 0x4D4E90;  // (packer, node, flag)
constexpr uintptr_t kAtlasPlaceCall = 0x52E8C5;
constexpr int kPackerPlaced = 8;  // int
constexpr int kPackerCount = 24;  // int
constexpr int kPackerNodes = 28;  // int next node index
constexpr int kPackerNodeLimit = 512;

// The game measures the depth of field focus every frame.
constexpr uintptr_t kFocus = 0xD6F90;  // (cutscene, out matrix)
constexpr uintptr_t kFocusCalls[] = {0x2E8219, 0x2F5C35, 0x58427B};
constexpr int kFocusDistance = 8972;               // float in the game object
constexpr uintptr_t kCurrentViewport = 0x14A8B30;  // int viewport being drawn
constexpr int kViewportPlayers = 26;               // char viewport index of each player

constexpr uintptr_t kDofDisable = 0x141F0C4;    // 2 turns depth of field off.
constexpr uintptr_t kCutscene = 0x141F0C8;      // Cutscene* while one is playing
constexpr uintptr_t kAllowCutSkip = 0x141F0B5;  // byte allowcutskip flag

inline uintptr_t Base() {
  static const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
  return base;
}

template <class T>
T& At(uintptr_t rva) {
  return *reinterpret_cast<T*>(Base() + rva);
}

inline const IMAGE_NT_HEADERS* Headers() {
  auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(Base());
  return reinterpret_cast<const IMAGE_NT_HEADERS*>(Base() + dos->e_lfanew);
}

// Checks for the supported build of the exe.
inline bool Supported() { return Headers()->FileHeader.TimeDateStamp == kTimeDateStamp; }

// Checks whether an address is inside the exe.
inline bool InImage(uintptr_t address) {
  return address >= Base() && address < Base() + Headers()->OptionalHeader.SizeOfImage;
}

}  // namespace game
