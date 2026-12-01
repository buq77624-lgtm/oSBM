#pragma once

#include "StarInputEvent.hpp"
#include "StarJson.hpp"
#include "StarString.hpp"
#include "StarVector.hpp"

#include "SDL3/SDL.h"

#include <array>
#include <functional>
#include <memory>
#include <vector>

namespace Star {

struct SafeAreaInsets {
  unsigned top = 0, left = 0, bottom = 0, right = 0;
  bool operator==(SafeAreaInsets const& o) const {
    return top == o.top && left == o.left && bottom == o.bottom && right == o.right;
  }
};

enum class MobileTouchLayout {
  Legacy,
  Revamped,
  Tablet
};

enum class DirectTouchGestureMode {
  // Cursor jumps to and tracks the finger's absolute screen position (the
  // long-standing behavior, kept as the default so upgrading users see no
  // change).
  Touchscreen,
  // Cursor moves relative to the finger's swipe delta, like a laptop
  // touchpad: swiping up moves the cursor up, not necessarily to the
  // finger's position.
  Touchpad
};

enum class MobileTouchActionKind {
  Key,
  KeyMacro,
  MouseButton,
  MouseWheelUp,
  MouseWheelDown,
  GyroToggle,
  GamepadAimModeToggle,
  ActionWheel,
  InventoryWheel,
  UiNavigation,
  BodyTech,
  TouchAimModeCycle,
  OverlayVisibilityCycle,
  AutoAimToggle,
  PauseToggle,
  ManipulatorWheel,
  None
};

struct MobileTouchAction {
  MobileTouchActionKind kind = MobileTouchActionKind::Key;
  Key key = Key::Space;
  MouseButton mouseButton = MouseButton::Left;
  UiNavigationDirection uiNavigationDirection = UiNavigationDirection::Down;
  List<Key> keys;
  // For KeyMacro: true = play the keys as an ordered sequence of taps,
  // false = hold all keys down together (a chord / key combination).
  bool macroSequential = true;
};

struct MobileTouchConfig {
  bool revamped = true;
  bool tabletMode = false;
  bool enabled = true;
  bool directTouchGestures = true;
  DirectTouchGestureMode directTouchGestureMode = DirectTouchGestureMode::Touchscreen;
  // What single-finger and two-finger direct touch gestures do, independent
  // of the touch overlay's configured buttons. Defaults match the
  // long-standing hardcoded behavior (single = aim/attack, two-finger =
  // secondary aim/use) so upgrading users see no change. MobileTouchActionKind::None
  // ("No Action" in the picker) makes the gesture do nothing but still move
  // the cursor.
  MobileTouchAction directTouchSingleAction = MobileTouchAction{MobileTouchActionKind::MouseButton, Key::Space, MouseButton::Left};
  MobileTouchAction directTouchTwoFingerAction = MobileTouchAction{MobileTouchActionKind::MouseButton, Key::Space, MouseButton::Right};
  // Relative cursor sensitivity/acceleration for Touchpad mode and drag-to-aim
  // buttons (0.0f acceleration = strictly linear 1:1 tracking).
  float touchpadSensitivity = 1.0f;
  float touchpadAcceleration = 0.0f;
  // When true, direct-touch gestures starting in the left movement zone only
  // pass taps through instead of hijacking aim on slight thumb slips.
  bool touchpadRightZoneOnly = false;
  // Vertical upward cursor offset in dp applied only to gameplay Touchscreen
  // direct-touch aiming so the user's fingertip does not hide the target block.
  float touchCursorOffsetY = 0.0f;
  // Draws a high-contrast state-colored virtual crosshair reticle (plus a
  // subtle finger-to-cursor tether when direct-touch offset is active).
  bool enhancedAimReticle = false;
  // Centers touch joysticks on the initial touch point within their hitbox.
  bool floatingJoysticks = false;
  // Deflection threshold [0.0f..1.0f] at which the revamped/tablet aim stick
  // starts firing selected hands (0.0f = immediate past deadzone, 1.0f = aim only).
  float aimStickAutoFireThreshold = 0.0f;
  // Multiplier applied to the directional aim stick's cursor radius.
  float directionalAimRadiusScale = 1.0f;
  // Whether the aim cursor is drawn while aiming with a joystick -- the
  // touch-screen's built-in aim-joystick element, or a physical controller's
  // aim stick (mirrored into MobileGamepadConfig, see there). Single source
  // of truth is this copy; the gamepad copy is kept in sync from it.
  bool joystickAimCursorEnabled = true;
  bool gyroEnabled = false;
  float opacity = 0.85f;
  float size = 1.0f;
  float outlineThickness = 1.5f;
  float deadzone = 0.15f;
  float gyroSensitivity = 1.0f;
  bool gyroInvertX = false;
  bool gyroInvertY = false;
  bool tapToInteract = false;
  bool previewBeforeBuild = true;
  bool autoAimAssist = false;
  float autoAimRange = 16.0f;
  bool autoTurnWithMovement = false;
  bool autoAttackOnLock = false;
  bool pauseOnInventory = false;
  bool hideTopRightHud = false;
  bool hapticsEnabled = true;
  float hapticStrength = 1.25f;
};

enum class MobileGamepadStickMode {
  Movement,
  Aim
};

struct MobileGamepadStickConfig {
  bool enabled = true;
  MobileGamepadStickMode mode = MobileGamepadStickMode::Movement;
  bool preciseAim = false;
  float deadzone = 0.18f;
  float sensitivity = 1.0f;
  bool invertX = false;
  bool invertY = false;
};

struct MobileGamepadConfig {
  bool enabled = true;
  float triggerThreshold = 0.45f;
  MobileGamepadStickConfig leftStick;
  MobileGamepadStickConfig rightStick;
  // Mirrors MobileTouchConfig::joystickAimCursorEnabled -- see there for why
  // this exists in both configs.
  bool joystickAimCursorEnabled = true;

  MobileGamepadConfig() {
    rightStick.mode = MobileGamepadStickMode::Aim;
  }
};

enum class MobileTouchElementKind {
  Joystick,
  AimJoystick,
  Button,
  DPad,
  HotbarSlider,
  TargetWheel,
  // Passive display, not a touch target: skipped entirely by hit-testing.
  PerformanceCounter
};

enum class PerformanceCounterMode {
  Fps,
  Detailed,
  // Used RAM against the platform's ceiling, plus the two caches that make up
  // most of it. The point is to see an out-of-memory crash coming and know
  // which memory setting to turn down before it happens.
  Memory
};

enum class MobileTouchPressMode {
  SinglePress,
  Repeat,
  Hold,
  Toggle
};

struct MobileTouchElement {
  String id;
  String label;
  MobileTouchElementKind kind = MobileTouchElementKind::Button;
  bool enabled = true;
  Vec2F position;
  float size = 1.0f;
  MobileTouchAction action;
  MobileTouchAction upAction;
  MobileTouchAction downAction;
  MobileTouchAction leftAction;
  MobileTouchAction rightAction;
  MobileTouchPressMode pressMode = MobileTouchPressMode::Hold;
  float aimSensitivity = 1.0f;
  bool preciseAim = false;
  // Only meaningful for kind == PerformanceCounter.
  PerformanceCounterMode perfCounterMode = PerformanceCounterMode::Fps;
  String sprite;
  bool hideWhenWindowsOpen = false;
  // For Button elements: holding and sliding the button's finger beyond a
  // small deadband steers the virtual cursor relatively (Touchpad-style).
  bool dragToAim = false;
  // For HotbarSlider elements: lays out slots 1-6 vertically instead of horizontally.
  bool vertical = false;
  // For TargetWheel elements: 0 = Horizontal, 1 = Vertical, 2 = 2-Column Grid.
  int targetWheelStyle = 0;
};

struct MobileGamepadBinding {
  ControllerButton button = ControllerButton::A;
  String label;
  bool enabled = true;
  MobileTouchAction action;
  MobileTouchPressMode pressMode = MobileTouchPressMode::SinglePress;
};


String keysName(List<Key> const& keys);
String actionName(MobileTouchAction const& action);
MobileTouchAction keyAction(Key key);
MobileTouchAction macroAction(List<Key> keys, bool sequential = true);
MobileTouchAction mouseAction(MouseButton button);
MobileTouchAction wheelAction(bool up);
MobileTouchAction gyroToggleAction();
MobileTouchAction gamepadAimModeToggleAction();
MobileTouchAction autoAimToggleAction();

struct MobileCombatState {
  bool inWorld = false;
  Vec2F playerScreenPos;
  bool hasLockTarget = false;
  Vec2F targetScreenPos;
  bool targetInAutoAttackRange = false;
  bool hasInteractTarget = false;
  Vec2F interactScreenPos;
  bool manualAimBlocked = false;
  bool combatItemEquipped = false;
  bool primaryWeapon = false;
  bool altWeapon = false;
  bool chargeWeaponEquipped = false;
  bool semiAutoWeaponEquipped = false;
  bool buildingItemEquipped = false;
  bool buildPlaceBackground = false;
  bool manualTargetLocked = false;
};
MobileTouchAction actionWheelAction();
MobileTouchAction inventoryWheelAction();
MobileTouchAction uiNavigationAction(UiNavigationDirection direction);
MobileTouchAction pauseToggleAction();
MobileTouchAction manipulatorWheelAction();
MobileTouchAction noneAction();
String pressModeName(MobileTouchPressMode mode);
MobileTouchPressMode pressModeFromName(String const& name, MobileTouchPressMode def = MobileTouchPressMode::Hold);
String perfCounterModeName(PerformanceCounterMode mode);
PerformanceCounterMode perfCounterModeFromName(String const& name, PerformanceCounterMode def = PerformanceCounterMode::Fps);
String touchLayoutName(MobileTouchLayout layout);
MobileTouchLayout touchLayoutFromName(String const& name, MobileTouchLayout def = MobileTouchLayout::Revamped);
void applyTabletPresetConfig(MobileTouchConfig& config);
std::vector<MobileTouchElement> defaultTouchElements(MobileTouchLayout layout);
std::vector<MobileTouchElement> defaultTouchElements(bool revamped = true);
String touchElementSprite(MobileTouchElement const& element, bool held = false, unsigned aimMode = 0, unsigned hotbarGroup = 0);
std::vector<MobileGamepadBinding> defaultGamepadBindings();
String elementKindName(MobileTouchElementKind kind);
MobileTouchElementKind elementKindFromName(String const& name);
List<Key> keysFromTouchAction(MobileTouchAction const& action);
JsonArray jsonFromKeys(List<Key> const& keys);
List<Key> keysFromText(String const& text);
List<Key> keysFromJson(Json const& json);
Json jsonFromTouchAction(MobileTouchAction const& action);
MobileTouchAction touchActionFromJson(Json const& json, MobileTouchAction def);
Json jsonFromTouchElement(MobileTouchElement const& element);
MobileTouchElement touchElementFromJson(Json const& json, MobileTouchElement def);
JsonArray jsonFromTouchElements(std::vector<MobileTouchElement> const& elements);
std::vector<MobileTouchElement> touchElementsFromConfig(Json const& config);
String gamepadStickModeName(MobileGamepadStickMode mode);
MobileGamepadStickMode gamepadStickModeFromName(String const& name, MobileGamepadStickMode def = MobileGamepadStickMode::Movement);
String directTouchGestureModeName(DirectTouchGestureMode mode);
DirectTouchGestureMode directTouchGestureModeFromName(String const& name, DirectTouchGestureMode def = DirectTouchGestureMode::Touchscreen);
Json jsonFromGamepadStick(MobileGamepadStickConfig const& stick);
MobileGamepadStickConfig gamepadStickFromJson(Json const& json, MobileGamepadStickConfig def);
MobileGamepadConfig gamepadConfigFromConfig(Json const& config);
JsonArray jsonFromGamepadBindings(std::vector<MobileGamepadBinding> const& bindings);
MobileGamepadBinding gamepadBindingFromJson(Json const& json, MobileGamepadBinding def);
std::vector<MobileGamepadBinding> gamepadBindingsFromConfig(Json const& config);

class MobileTouchInputAdapter {
public:
  explicit MobileTouchInputAdapter(Vec2U* windowSize, Vec2U* renderCanvasSize = nullptr, float* displayScale = nullptr, SafeAreaInsets* safeArea = nullptr);
  ~MobileTouchInputAdapter();

  void setConfig(MobileTouchConfig config);
  void setGameplayActive(bool active);
  void setInterfaceObstructed(bool obstructed);
  void setHotbarGroup(unsigned group);
  void setHotbarSlot(int slot);
  void setFacingLeft(bool left);
  void setCombatState(MobileCombatState const& state);
  void setHudHitTest(std::function<bool(Vec2F const&)> test);
  void setUiScrollHitTest(std::function<bool(Vec2F const&)> test);
  void setInteractTapHandler(std::function<bool(Vec2F const&)> handler);
  void setTextureLoader(std::function<uintptr_t(String const&)> loader);
  void setHudVisibilityHandler(std::function<void(bool)> handler);
  void setPauseToggleHandler(std::function<void()> handler);
  void setManipulatorWheelHandler(std::function<void(bool, bool, bool, Vec2F const&, Vec2F const&)> handler);
  void setHapticHandler(std::function<void(int, int)> handler);
  void snapCursorToGamePos(Vec2F const& gameCanvasPos);
  void setGyroAvailable(bool available);
  void setElements(std::vector<MobileTouchElement> elements);
  void beginFrame();
  void endFrame();
  void appendGeneratedEvents(List<InputEvent>& outEvents);
  bool gyroSensorRequested() const;
  bool autoAimRuntimeActive() const;
  void setGyroInput(std::array<float, 3> const& data, bool hasData, SDL_DisplayOrientation orientation);
  bool processSdlEvent(SDL_Event const& event);
  void cancelAll();
  void drawOverlay(float fps);
  bool overlayEnabled() const;

private:
  class Impl;
  std::unique_ptr<Impl> m_impl;
};

class MobileGamepadInputAdapter {
public:
  explicit MobileGamepadInputAdapter(Vec2U* renderCanvasSize);
  ~MobileGamepadInputAdapter();

  void setConfig(MobileGamepadConfig config);
  void setBindings(std::vector<MobileGamepadBinding> bindings);
  void beginFrame();
  void endFrame();
  void appendGeneratedEvents(List<InputEvent>& outEvents);
  bool processInputEvent(InputEvent const& event, List<InputEvent>& passthroughEvents);
  void cancelAll();

private:
  class Impl;
  std::unique_ptr<Impl> m_impl;
};

}
