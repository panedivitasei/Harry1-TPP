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
constexpr int kDeviceRescan = 176;               // byte flag for finding controllers again
constexpr int kKeyboardDevice = 16;              // Keyboard* with key states at +8
constexpr int kKeyboardPressed = 520;            // byte[256] keys pressed this frame
constexpr int kMouseDevice = 24;                 // Mouse*

// Fields of a device object.
constexpr int kDeviceRightX = 20;   // float from -1 to 1
constexpr int kDeviceRightY = 24;
constexpr int kDeviceLeftTrigger = 28;  // float from 0 to 1
constexpr int kDeviceRightTrigger = 32;
constexpr int kDeviceButtons = 60;      // One byte per button.
constexpr int kDeviceConnected = 764;   // byte
constexpr int kDeviceAxes = 772;        // float[]

// The input manager stores the key bindings of each slot.
constexpr uintptr_t kInputManager = 0x1419610;  // InputManager*
constexpr int kMappingEntries = 21;
constexpr int kMappingSize = 92;
constexpr int kLiveMappings = 8;           // + kMappingSize * slot
constexpr int kEditMappings = 744;         // + kMappingSize * player
constexpr int kInputMouseIdle = 2944;      // float seconds since the mouse moved
constexpr int kInputSlots = 2948;          // int16[2] device slot of each edit mapping
constexpr int kInputPrimaryPlayer = 2959;  // char player on the first keyboard
constexpr int kInputMenuMode = 2960;       // byte flag for an open menu

constexpr uintptr_t kMenuSelected = 0x138D9FB;  // byte flag for a selected menu option
constexpr uintptr_t kMenuWasSelected = 0x138DA5C;  // the same flag from the last frame
constexpr uintptr_t kMenuReset = 0x430360;
constexpr uintptr_t kDoorMenuResetCall = 0x21253A;

// The hub's displays share one set of inputs.
constexpr uintptr_t kDisplayInput = 0x1CC500;      // (displays)
constexpr uintptr_t kDisplayInputCall = 0x1CC3BC;
constexpr int kDisplayUseMouse = 436;  // byte flag that pulls the pointer to the mouse

// The options menu adds its rows every frame.
constexpr uintptr_t kMenuAddRow = 0x2DB70;  // (menu, text)
constexpr int kMenuSelectedRow = 52;        // int
constexpr int kMenuLeft = 92;               // int flag for a left press
constexpr int kMenuRight = 96;              // int flag for a right press
constexpr int kMenuChosen = 100;            // int flag for a selected row
constexpr int kMenuRowsDrawn = 144;         // int rows added this frame
constexpr uintptr_t kMenuSound = 0x138C1A8;  // int sound played by the menu
constexpr uintptr_t kSoundIndex = 0xA0A10;   // (id)
constexpr int kToggleSound = 69;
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
constexpr uintptr_t kInputPoll = 0x52ECF0;  // (manager, slot, out)
constexpr uintptr_t kInputPollCall = 0x50E317;
constexpr int kPolledSticks = 8;         // byte[4] in that output, 128 in the middle
constexpr int kPolledTriggers = 12;      // byte[4]
constexpr int kPolledButtons = 16;       // uint32
constexpr uint32_t kButtonLeft = 0x8000;
constexpr uint32_t kButtonRight = 0x2000;
constexpr uint32_t kButtonUp = 0x1000;
constexpr uint32_t kButtonDown = 0x4000;
constexpr uint32_t kButtonJump = 0x40;
constexpr uint32_t kButtonPreviousSpell = 0x4;
constexpr uint32_t kButtonNextSpell = 0x8;
constexpr uint32_t kPolledKept = 0xA0;  // Action and special.

// Fields of the Control Setup screen.
constexpr uintptr_t kControlScreen = 0x13F47F0;
constexpr int kScreenRowCount = 3552;
constexpr int kScreenCursor = 3556;
constexpr int kScreenRows = 3560;   // Row*
constexpr int kScreenState = 3632;  // 0 browsing, 1 capturing a binding
constexpr int kScreenDelay = 3636;
constexpr int kScreenDelayReset = 3640;
constexpr int kScreenSlots = 3684;               // int16[2] device slot of each player
constexpr int kScreenFirstSlots = 3688;          // int16[2] the same slots when the screen opened
constexpr int kScreenPlayer = 3697;              // char selected player
constexpr int kScreenWarning = 3705;             // byte flag for a missing binding
constexpr uintptr_t kControlRows = 0x13F56C0;    // The game's own rows.
constexpr uintptr_t kControlLabels = 0x1485CB0;  // const char*[47]
constexpr uintptr_t kControlInit = 0x52E580;     // Sets up the labels and rows.
constexpr uintptr_t kControlInitCall = 0x2A62C3;
constexpr uintptr_t kBindingCapture = 0x5417C0;  // (manager, slot mask, mode, out) -> slot or -1
constexpr uintptr_t kBindingCaptureCall = 0x533FA3;
constexpr uintptr_t kDevicePickCall = 0x533E53;   // Another capture call for picking a device.
constexpr uintptr_t kScreenLoad = 0x4DC4E0;       // (screen, slot, player)
constexpr uintptr_t kPrimaryKeyboard = 0x5578D0;  // (manager, slot of player 1, slot of player 2)
constexpr uintptr_t kMouseToggleCall = 0x534353;
constexpr uintptr_t kJoin = 0x4E2660;  // (manager, player, title screen, slot out, slot mask)
constexpr uintptr_t kJoinCall = 0x5A776;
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

// Fields of a character that casts Leviosa.
constexpr uintptr_t kLevitateState = 0x10565B0;  // int state id of the spell
constexpr int kCharacterSteering = 5664;
constexpr int kCharacterState = 1804;       // int16
constexpr int kCharacterHeld = 1752;        // Piece* being levitated
constexpr int kCharacterTarget = 2304;       // Gizmo* marked by the ring
constexpr int kCharacterTargetPlace = 2288;  // float[3]
constexpr int kCharacterPose = 1792;        // int16 animation of the spell
constexpr int kCharacterHeading = 176;      // uint16 direction to turn to
constexpr int kCharacterVelocity = 7016;    // float[3]
constexpr int kCharacterAnimations = 7000;  // Animations of the character.
constexpr int kCharacterWalks = 6898;       // int16[3] tiptoe, walk and run animations
constexpr int kCharacterData = 7008;
constexpr int kDataInfo = 72;
constexpr int kInfoSpeeds = 64;  // float[3] tiptoe, walk and run speeds
constexpr int kInfoFlags = 160;
constexpr uint32_t kInfoNoTiptoe = 8;
constexpr int kPadSpeed = 44;  // float walking speed asked for
constexpr int kPadFlags = 98;  // byte
constexpr uint8_t kPadFollowsCursor = 0x80;
constexpr int kPadStick = 166;  // Left stick and directional pad bytes in the pad record.

// The spell wheel picks a spell with the direction of the left stick.
constexpr uintptr_t kWheelState = 0x1056778;  // int state id of choosing a spell
constexpr uintptr_t kWheelAim = 0x65F20;      // (wheel, pad, player)
constexpr uintptr_t kWheelAimCall = 0xB4107;
constexpr int kPadAngle = 42;      // uint16 direction, clockwise from up
constexpr int kPadStickPush = 48;  // float[2]

// The spell's entry in the state table holds the function that roots the caster.
constexpr uintptr_t kLevitateUpdate = 0x153A30;  // (character)
constexpr uintptr_t kLevitateUpdateSlot = 0x105E140;

// The animation picker first chooses a pad for the character.
constexpr uintptr_t kChoosePad = 0x1631D0;  // (character, pad, 0)
constexpr uintptr_t kChoosePadCall = 0x2627F5;
constexpr uintptr_t kHasAnimation = 0x4FCA0;           // (animations, id)
constexpr int kRaisedWandWalks[] = {557, 558, 559};  // Tiptoe, walk and run with the wand held up.

// The caster has to keep a target during the spell.
constexpr uintptr_t kSetTarget = 0x2F660;  // (character, kind, gizmo, flags, piece)
constexpr uintptr_t kSetTargetCall = 0x1514AD;

// The spell pulls an object to a goal in the space of its area.
constexpr uintptr_t kSteer = 0x1D52E0;  // (steering, character, body, area, push, scale)
constexpr uintptr_t kSteerCall = 0x150EAC;
constexpr uintptr_t kMoveGoal = 0x1D75F0;  // (steering, seconds, area)
constexpr uintptr_t kMoveGoalCall = 0x151694;
constexpr uintptr_t kPull = 0x1D4E30;  // (steering, body, area, force, pull, seconds, world)
constexpr uintptr_t kPullCall = 0x14F5D7;
constexpr uintptr_t kTurn = 0x1D4AC0;  // (steering, body, area, spin, seconds, rotation)
constexpr uintptr_t kTurnCall = 0x14F6DE;
constexpr uintptr_t kApplyForce = 0x1A2490;  // (object, force, point)
constexpr uintptr_t kApplyForceCall = 0x14F792;
constexpr uintptr_t kJoinForceCall = 0x14FB37;  // Applies the same force to a joining piece.
constexpr uintptr_t kDrag = 0x1D48F0;  // (steering, body)
constexpr uintptr_t kDragCall = 0x14F7CC;
constexpr uintptr_t kSnap = 0x147510;  // (gizmo, entry, force, unused, world)
constexpr uintptr_t kSnapCall = 0x150676;
constexpr uintptr_t kStartJoin = 0x147C90;  // (gizmo, entry, joint, other, other joint, world)
constexpr uintptr_t kStartJoinCalls[] = {0x14E0D9, 0x14E583, 0x14E786};
constexpr uintptr_t kTurnStrength = 0x105BED8;  // float
constexpr uintptr_t kGoalSink = 0x105BEB0;      // float distance of a hovering goal below the top of its area
constexpr uintptr_t kTickSeconds = 0x141938C;   // float
constexpr int kSteeringGoal = 48;               // float[3] in the space of the area
constexpr int kSteeringVelocity = 128;          // float[3]
constexpr int kSteeringMatrix = 176;            // float[16]
constexpr int kSteeringStrength = 252;          // float
constexpr int kSteeringMode = 292;              // uint16
constexpr uint16_t kSteeringKeepsGoal = 2;
constexpr uint16_t kSteeringLiftsFirst = 8;
constexpr int kSteeringFlags = 294;  // byte
constexpr uint8_t kSteeringPaused = 0x10;

// Fields of a levitation area.
constexpr int kAreaBase = 52;    // float height of the bottom
constexpr int kAreaSize = 64;    // float half width, half depth and height
constexpr int kAreaHeight = 72;  // float
constexpr int kAreaLeash = 88;   // float distance allowed from the caster
constexpr int kAreaFlags = 92;   // uint16
constexpr uint16_t kAreaClamped = 1;
constexpr uint16_t kAreaAxes = 4;
constexpr uint16_t kAreaMargins = 8;
constexpr int kAreaShape = 96;  // int 0 floor, 1 wall
constexpr int kAreaWall = 1;
constexpr int kAreaNoShape = 2;
constexpr int kAreaBytes = 112;

// A gizmo holds one levitation area with its pieces.
constexpr uintptr_t kFindGizmo = 0x149450;  // (manager, character)
constexpr uintptr_t kFindGizmoCall = 0x1517AD;
constexpr uintptr_t kFindPiece = 0x14A620;     // (gizmo, character) -> entry
constexpr uintptr_t kPieceOutside = 0x151E90;  // (gizmo, entry)
constexpr uintptr_t kPieceOutsideCalls[] = {0x14DC5B, 0x14EFBF};
constexpr int kGizmoList = 88;        // First node of the manager.
constexpr int kGizmoNode = 24;        // Next node.
constexpr int kGizmoPosition = 96;    // float[3]
constexpr int kGizmoOffset = 400;     // float[3]
constexpr int kGizmoState = 114;      // byte
constexpr uint8_t kGizmoActive = 3;
constexpr int kGizmoStructure = 176;  // Parts that the pieces join to.
constexpr int kGizmoArea = 208;
constexpr int kGizmoRadius = 328;  // float
constexpr int kGizmoBottom = 352;  // float depth of the box below the gizmo
constexpr int kGizmoFlags = 356;   // uint32
constexpr uint32_t kGizmoNeedsSight = 0x20;
constexpr uint32_t kGizmoReturns = 0x100;
constexpr uint32_t kGizmoLocks = 0x400;
constexpr uint32_t kGizmoSnaps = 0x10000;
constexpr int kGizmoPartsSlot = 54;  // Virtual function that returns the pieces.

// Each piece has an entry in a list.
constexpr int kEntryFirst = 40;
constexpr int kEntryNext = 8;
constexpr int kEntryObject = 16;
constexpr int kEntryPiece = 40;
constexpr int kObjectModel = 32;
constexpr int kModelRigid = 272;
constexpr int kModelMatrixSlot = 1;  // Virtual function that copies the matrix.
constexpr int kPieceHome = 64;       // float[3]
constexpr int kPieceUpperJoints = 80;       // float*[40]
constexpr int kPieceStructureJoints = 224;  // float*[256]
constexpr int kPieceLowerJoints = 400;      // float*[40]
constexpr int kPieceJointLimit = 40;
constexpr int kStructureJointLimit = 256;
constexpr int kPieceState = 720;  // int
constexpr int kPieceHeld = 1;
constexpr int kPieceJoining = 2;
constexpr int kPieceJoined = 3;
constexpr int kPieceJoinTarget = 816;  // float[3] in the world
constexpr int kPieceJoinPoint = 832;   // float[3] on the piece
constexpr int kPieceStateTime = 800;  // float seconds in the state
constexpr int kHeldBody = 760;

// Fields of a levitated body.
constexpr uintptr_t kBodyPosition = 0x1D7090;    // (body, out)
constexpr uintptr_t kMatrixRotation = 0x50C380;  // (matrix, out)
constexpr uintptr_t kWake = 0x33DEF0;            // (rigid)
constexpr int kBodyRigid = 16;
constexpr int kRigidMatrix = 96;
constexpr int kRigidMotion = 168;
constexpr int kMotionVelocity = 32;  // float[3]
constexpr int kMotionSpin = 48;      // float[3]

constexpr uintptr_t kWorldPhysics = 0x100350;
constexpr int kPhysicsGravity = 20;  // float, negative is down
constexpr uintptr_t kGround = 0x2ADE0;  // (character, position, radius, mask)
constexpr float kNoGround = 2000000.0f;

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
