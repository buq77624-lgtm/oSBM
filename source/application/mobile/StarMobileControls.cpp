#include "StarApplication.hpp"
#include "StarApplicationController.hpp"
#include "StarByteArray.hpp"
#include "StarFile.hpp"
#include "StarJsonExtra.hpp"
#include "StarLogging.hpp"
#include "StarMemoryUsage.hpp"
#include "StarRenderer_gles.hpp"
#include "StarSignalHandler.hpp"
#include "StarTickRateMonitor.hpp"
#include "StarTime.hpp"
#include "StarPlatformServices_mobile.hpp"
#if STAR_SYSTEM_ANDROID
#include "mobile/android/StarAndroidFileAccessBridge.hpp"
#elif STAR_SYSTEM_IOS
#include "mobile/ios/StarIosFileAccessBridge.hpp"
extern "C" void StarIosBridge_setSdlWindow(void* window);
extern "C" void StarIosBridge_getSafeAreaInsets(float* top, float* left, float* bottom, float* right);
extern "C" int  StarIosBridge_getInterfaceOrientation();
#endif

#include "SDL3/SDL.h"
#if defined(STAR_SYSTEM_ANDROID) || defined(STAR_SYSTEM_IOS) || defined(STAR_SYSTEM_SWITCH)
// See StarMobilePlatform.cpp: on a desktop launcher build the GL symbols come
// from GLEW (via StarRenderer_gles.hpp), so SDL's GLES2 header must not be
// pulled in here or its extern decls clash with GLEW's function-pointer macros.
#include "SDL3/SDL_opengles2.h"
#endif

#include "imgui.h"
#include "imgui_impl_opengl3.h"
#include "imgui_impl_sdl3.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>
#ifdef STAR_SYSTEM_ANDROID
#include <android/log.h>
#include <jni.h>
#endif

#include "mobile/StarMobileControls.hpp"
#include "mobile/StarMobileLauncherSupport.hpp"

namespace Star {

String keysName(List<Key> const& keys) {
  StringList keyNames;
  for (auto key : keys)
    keyNames.append(KeyNames.getRight(key));
  return keyNames.join("+");
}

String actionName(MobileTouchAction const& action) {
  switch (action.kind) {
    case MobileTouchActionKind::Key:
      return KeyNames.getRight(action.key);
    case MobileTouchActionKind::KeyMacro:
      return action.keys.empty() ? launcherTextStatic("touchAction.macro", "Macro") : keysName(action.keys);
    case MobileTouchActionKind::MouseButton:
      return action.mouseButton == MouseButton::Left ? launcherTextStatic("touchAction.leftMouse", "Left Mouse")
          : action.mouseButton == MouseButton::Right ? launcherTextStatic("touchAction.rightMouse", "Right Mouse")
          : MouseButtonNames.getRight(action.mouseButton);
    case MobileTouchActionKind::MouseWheelUp:
      return launcherTextStatic("touchAction.scrollUp", "Scroll Up");
    case MobileTouchActionKind::MouseWheelDown:
      return launcherTextStatic("touchAction.scrollDown", "Scroll Down");
    case MobileTouchActionKind::GyroToggle:
      return launcherTextStatic("touchAction.gyroToggle", "Gyro Toggle");
    case MobileTouchActionKind::GamepadAimModeToggle:
      return launcherTextStatic("gamepadAction.aimModeToggle", "Toggle Aim Mode");
    case MobileTouchActionKind::BodyTech:
      return launcherTextStatic("touchAction.bodyTech", "Dash / body tech");
    case MobileTouchActionKind::TouchAimModeCycle:
      return launcherTextStatic("touchAction.aimMode", "Cycle touch aim mode");
    case MobileTouchActionKind::OverlayVisibilityCycle:
      return launcherTextStatic("touchAction.visibility", "Cycle controls visibility");
    case MobileTouchActionKind::AutoAimToggle:
      return launcherTextStatic("touchAction.autoAimToggle", "Toggle Auto-Aim");
    case MobileTouchActionKind::PauseToggle:
      return launcherTextStatic("touchAction.pauseToggle", "Pause Toggle");
    case MobileTouchActionKind::ManipulatorWheel:
      return launcherTextStatic("touchAction.mmWheel", "MM Wheel");
    case MobileTouchActionKind::ActionWheel:
      return launcherTextStatic("gamepadAction.actionWheel", "Action Wheel");
    case MobileTouchActionKind::InventoryWheel:
      return launcherTextStatic("gamepadAction.inventoryWheel", "Inventory Wheel");
    case MobileTouchActionKind::UiNavigation:
      return action.uiNavigationDirection == UiNavigationDirection::Up ? launcherTextStatic("gamepadAction.selectionUp", "Selection Up")
          : action.uiNavigationDirection == UiNavigationDirection::Down ? launcherTextStatic("gamepadAction.selectionDown", "Selection Down")
          : action.uiNavigationDirection == UiNavigationDirection::Left ? launcherTextStatic("gamepadAction.selectionLeft", "Selection Left")
          : launcherTextStatic("gamepadAction.selectionRight", "Selection Right");
    default:
      return launcherTextStatic("touchAction.none", "None");
  }
}

MobileTouchAction keyAction(Key key) {
  MobileTouchAction action;
  action.kind = MobileTouchActionKind::Key;
  action.key = key;
  return action;
}

MobileTouchAction macroAction(List<Key> keys, bool sequential) {
  MobileTouchAction action;
  action.kind = MobileTouchActionKind::KeyMacro;
  action.keys = std::move(keys);
  action.macroSequential = sequential;
  return action;
}

MobileTouchAction mouseAction(MouseButton button) {
  MobileTouchAction action;
  action.kind = MobileTouchActionKind::MouseButton;
  action.mouseButton = button;
  return action;
}

MobileTouchAction wheelAction(bool up) {
  MobileTouchAction action;
  action.kind = up ? MobileTouchActionKind::MouseWheelUp : MobileTouchActionKind::MouseWheelDown;
  return action;
}

MobileTouchAction gyroToggleAction() {
  MobileTouchAction action;
  action.kind = MobileTouchActionKind::GyroToggle;
  return action;
}

MobileTouchAction gamepadAimModeToggleAction() {
  MobileTouchAction action;
  action.kind = MobileTouchActionKind::GamepadAimModeToggle;
  return action;
}

MobileTouchAction actionWheelAction() {
  MobileTouchAction action;
  action.kind = MobileTouchActionKind::ActionWheel;
  return action;
}

MobileTouchAction inventoryWheelAction() {
  MobileTouchAction action;
  action.kind = MobileTouchActionKind::InventoryWheel;
  return action;
}

MobileTouchAction uiNavigationAction(UiNavigationDirection direction) {
  MobileTouchAction action;
  action.kind = MobileTouchActionKind::UiNavigation;
  action.uiNavigationDirection = direction;
  return action;
}

MobileTouchAction noneAction() {
  MobileTouchAction action;
  action.kind = MobileTouchActionKind::None;
  return action;
}

MobileTouchAction autoAimToggleAction() {
  MobileTouchAction action;
  action.kind = MobileTouchActionKind::AutoAimToggle;
  return action;
}

MobileTouchAction pauseToggleAction() {
  MobileTouchAction action;
  action.kind = MobileTouchActionKind::PauseToggle;
  return action;
}

MobileTouchAction manipulatorWheelAction() {
  MobileTouchAction action;
  action.kind = MobileTouchActionKind::ManipulatorWheel;
  return action;
}

String pressModeName(MobileTouchPressMode mode) {
  switch (mode) {
    case MobileTouchPressMode::SinglePress:
      return "single";
    case MobileTouchPressMode::Repeat:
      return "repeat";
    case MobileTouchPressMode::Toggle:
      return "toggle";
    default:
      return "hold";
  }
}

MobileTouchPressMode pressModeFromName(String const& name, MobileTouchPressMode def) {
  if (name.equals("single", String::CaseInsensitive) || name.equals("singlePress", String::CaseInsensitive))
    return MobileTouchPressMode::SinglePress;
  if (name.equals("repeat", String::CaseInsensitive) || name.equals("rapidFire", String::CaseInsensitive))
    return MobileTouchPressMode::Repeat;
  if (name.equals("toggle", String::CaseInsensitive))
    return MobileTouchPressMode::Toggle;
  if (name.equals("hold", String::CaseInsensitive))
    return MobileTouchPressMode::Hold;
  return def;
}

String perfCounterModeName(PerformanceCounterMode mode) {
  switch (mode) {
    case PerformanceCounterMode::Detailed:
      return "detailed";
    case PerformanceCounterMode::Memory:
      return "memory";
    default:
      return "fps";
  }
}

PerformanceCounterMode perfCounterModeFromName(String const& name, PerformanceCounterMode def) {
  if (name.equals("detailed", String::CaseInsensitive))
    return PerformanceCounterMode::Detailed;
  if (name.equals("memory", String::CaseInsensitive))
    return PerformanceCounterMode::Memory;
  if (name.equals("fps", String::CaseInsensitive))
    return PerformanceCounterMode::Fps;
  return def;
}

String touchLayoutName(MobileTouchLayout layout) {
  switch (layout) {
    case MobileTouchLayout::Legacy:
      return "legacy";
    case MobileTouchLayout::Tablet:
      return "tablet";
    default:
      return "revamped";
  }
}

MobileTouchLayout touchLayoutFromName(String const& name, MobileTouchLayout def) {
  if (name.equals("legacy", String::CaseInsensitive))
    return MobileTouchLayout::Legacy;
  if (name.equals("tablet", String::CaseInsensitive))
    return MobileTouchLayout::Tablet;
  if (name.equals("revamped", String::CaseInsensitive))
    return MobileTouchLayout::Revamped;
  return def;
}

void applyTabletPresetConfig(MobileTouchConfig& config) {
  config.revamped = true;
  config.tabletMode = true;
  config.enabled = true;
  config.directTouchGestures = true;
  config.directTouchGestureMode = DirectTouchGestureMode::Touchpad;
  config.directTouchSingleAction = noneAction();
  config.directTouchTwoFingerAction = noneAction();
  config.touchpadSensitivity = 1.45f;
  config.touchpadAcceleration = 1.2f;
  config.touchpadRightZoneOnly = true;
  config.touchCursorOffsetY = 68.0f;
  config.enhancedAimReticle = true;
  config.floatingJoysticks = true;
  config.aimStickAutoFireThreshold = 0.82f;
  config.directionalAimRadiusScale = 1.45f;
  config.joystickAimCursorEnabled = true;
  config.tapToInteract = true;
  config.previewBeforeBuild = true;
  config.autoAimAssist = true;
  config.autoAimRange = 16.0f;
  config.autoTurnWithMovement = true;
  config.autoAttackOnLock = true;
  config.pauseOnInventory = false;
  config.hideTopRightHud = true;
}

std::vector<MobileTouchElement> defaultTouchElements(MobileTouchLayout layout) {
  if (layout == MobileTouchLayout::Tablet) {
    std::vector<MobileTouchElement> elements;
    auto button = [&](String id, String label, Vec2F position, float size, MobileTouchAction action,
        String sprite, MobileTouchPressMode mode = MobileTouchPressMode::Hold, bool right = false, bool dragToAim = false) {
      MobileTouchElement element;
      element.id = std::move(id);
      element.label = std::move(label);
      element.position = position;
      element.size = size;
      element.action = std::move(action);
      element.pressMode = mode;
      element.sprite = std::move(sprite);
      element.hideWhenWindowsOpen = right;
      element.dragToAim = dragToAim;
      elements.push_back(std::move(element));
    };
    auto single = MobileTouchPressMode::SinglePress;

    // Compact utility buttons tucked cleanly beneath the top-left status bar
    button("pause", launcherTextStatic("touchElement.revampedPause", "Pause"), {0.030f, 0.125f}, 0.56f, pauseToggleAction(), "pause", single);
    MobileTouchAction visibility; visibility.kind = MobileTouchActionKind::OverlayVisibilityCycle;
    button("hideUI", launcherTextStatic("touchElement.showHideControls", "Show / hide controls"), {0.078f, 0.125f}, 0.56f, visibility, "hideUI", single);
    button("chat", launcherTextStatic("touchElement.revampedChat", "Chat"), {0.126f, 0.125f}, 0.56f, keyAction(Key::Return), "chat", single);

    // Left thumb hotbar group swap and precision modifiers above the joystick
    button("shift", launcherTextStatic("touchElement.walkPreciseMining", "Walk / precise mining"), {0.050f, 0.57f}, 0.78f, keyAction(Key::LShift), "shifttoggle", MobileTouchPressMode::Toggle);
    button("freelook", launcherTextStatic("touchElement.lookAround", "Look around"), {0.125f, 0.58f}, 0.74f, keyAction(Key::LCtrl), "freelook", MobileTouchPressMode::Hold, false, true);
    button("hotbarGroup", launcherTextStatic("touchElement.swapHotbars", "Swap hotbars"), {0.200f, 0.62f}, 0.70f, keyAction(Key::X), "cyclehotbar_1", single);

    // Tablet 1-6 quick hotbar slider capsule (movable, resizable, horizontal or vertical)
    MobileTouchElement hotbarSlider;
    hotbarSlider.id = "hotbarSlider";
    hotbarSlider.label = launcherTextStatic("touchElement.hotbarSlider", "Hotbar 1-6");
    hotbarSlider.kind = MobileTouchElementKind::HotbarSlider;
    hotbarSlider.position = {0.50f, 0.92f};
    hotbarSlider.size = 1.0f;
    hotbarSlider.vertical = false;
    hotbarSlider.hideWhenWindowsOpen = true;
    elements.push_back(std::move(hotbarSlider));

    // Right thumb natural arc (primary/secondary support hold-and-drag aiming)
    button("aimLeftHand", launcherTextStatic("touchElement.primary", "Primary"), {0.88f, 0.74f}, 1.15f, mouseAction(MouseButton::Left), "leftmouse", MobileTouchPressMode::Hold, true, true);
    button("aimRightHand", launcherTextStatic("touchElement.secondary", "Secondary"), {0.78f, 0.82f}, 1.00f, mouseAction(MouseButton::Right), "rightmouse", MobileTouchPressMode::Hold, true, true);
    button("jump", launcherTextStatic("touchElement.revampedJump", "Jump"), {0.92f, 0.57f}, 0.95f, keyAction(Key::Space), "jump", MobileTouchPressMode::Hold, true);
    MobileTouchAction dash; dash.kind = MobileTouchActionKind::BodyTech;
    button("tech", launcherTextStatic("touchElement.dashBodyTech", "Dash / body tech"), {0.81f, 0.63f}, 0.82f, dash, "bodytech", single, true);
    button("headTech", launcherTextStatic("touchElement.headTech", "Head tech"), {0.84f, 0.47f}, 0.78f, keyAction(Key::F), "headtech", MobileTouchPressMode::Hold, true);
    button("autoAim", launcherTextStatic("touchElement.autoAimShort", "AIM"), {0.76f, 0.50f}, 0.76f, autoAimToggleAction(), "buttonempty", single, true);
    button("interact", launcherTextStatic("touchElement.interact", "E"), {0.94f, 0.43f}, 0.80f, keyAction(Key::E), "buttonempty", single, true);
    button("astrolabe", launcherTextStatic("touchElement.astrolabe", "Wheel"), {0.945f, 0.24f}, 0.88f, actionWheelAction(), "buttonempty", MobileTouchPressMode::Hold, false);
    button("mmWheel", launcherTextStatic("touchElement.mmWheel", "MM"), {0.945f, 0.14f}, 0.84f, manipulatorWheelAction(), "buttonempty", MobileTouchPressMode::Hold, true);

    MobileTouchElement targetWheel;
    targetWheel.id = "targetWheel";
    targetWheel.label = launcherTextStatic("touchElement.targetWheel", "Target Lock");
    targetWheel.kind = MobileTouchElementKind::TargetWheel;
    targetWheel.position = {0.76f, 0.15f};
    targetWheel.size = 1.0f;
    targetWheel.vertical = false;
    targetWheel.hideWhenWindowsOpen = true;
    elements.push_back(std::move(targetWheel));

    MobileTouchElement moveStick;
    moveStick.id = "joystick";
    moveStick.label = launcherTextStatic("touchElement.move", "Move");
    moveStick.kind = MobileTouchElementKind::Joystick;
    moveStick.position = {0.11f, 0.78f};
    moveStick.size = 1.45f;
    moveStick.sprite = "joystick_move";
    elements.push_back(std::move(moveStick));

    MobileTouchElement aimStick;
    aimStick.id = "aimJoystick";
    aimStick.label = launcherTextStatic("touchElement.aimJoystick", "Aim");
    aimStick.kind = MobileTouchElementKind::AimJoystick;
    aimStick.enabled = false;
    aimStick.position = {0.72f, 0.68f};
    aimStick.size = 1.35f;
    aimStick.preciseAim = true;
    aimStick.aimSensitivity = 1.1f;
    aimStick.sprite = "joystick_mouse";
    aimStick.hideWhenWindowsOpen = true;
    elements.push_back(std::move(aimStick));

    return elements;
  }

  if (layout == MobileTouchLayout::Revamped) {
    std::vector<MobileTouchElement> elements;
    auto button = [&](String id, String label, Vec2F position, MobileTouchAction action,
        String sprite, MobileTouchPressMode mode = MobileTouchPressMode::Hold, bool right = false, bool dragToAim = false) {
      MobileTouchElement element;
      element.id = std::move(id);
      element.label = std::move(label);
      element.position = position;
      element.size = 0.85f;
      element.action = std::move(action);
      element.pressMode = mode;
      element.sprite = std::move(sprite);
      element.hideWhenWindowsOpen = right;
      element.dragToAim = dragToAim;
      elements.push_back(std::move(element));
    };
    auto single = MobileTouchPressMode::SinglePress;
    button("hotbarPrevious", launcherTextStatic("touchElement.previousSlot", "Previous slot"), {0.09f, 0.49f}, wheelAction(true), "cyclehotbar_left", single);
    button("hotbarNext", launcherTextStatic("touchElement.nextSlot", "Next slot"), {0.16f, 0.47f}, wheelAction(false), "cyclehotbar_right", single);
    button("leftHand", launcherTextStatic("touchElement.revampedLeftHand", "Left hand"), {0.24f, 0.53f}, mouseAction(MouseButton::Left), "leftmouse");
    button("rightHand", launcherTextStatic("touchElement.revampedRightHand", "Right hand"), {0.28f, 0.65f}, mouseAction(MouseButton::Right), "rightmouse");
    button("shift", launcherTextStatic("touchElement.walkPreciseMining", "Walk / precise mining"), {0.28f, 0.77f}, keyAction(Key::LShift), "shifttoggle", MobileTouchPressMode::Toggle);
    button("freelook", launcherTextStatic("touchElement.lookAround", "Look around"), {0.28f, 0.89f}, keyAction(Key::LCtrl), "freelook", MobileTouchPressMode::Hold, false, true);
    MobileTouchAction aimMode; aimMode.kind = MobileTouchActionKind::TouchAimModeCycle;
    button("aimMode", launcherTextStatic("touchElement.aimMode", "Aim mode"), {0.34f, 0.90f}, aimMode, "cyclestick_left", single);
    button("hotbarGroup", launcherTextStatic("touchElement.swapHotbars", "Swap hotbars"), {0.40f, 0.90f}, keyAction(Key::X), "cyclehotbar_1", single);
    MobileTouchAction visibility; visibility.kind = MobileTouchActionKind::OverlayVisibilityCycle;
    button("hideUI", launcherTextStatic("touchElement.showHideControls", "Show / hide controls"), {0.035f, 0.73f}, visibility, "hideUI", single);
    button("pause", launcherTextStatic("touchElement.revampedPause", "Pause"), {0.035f, 0.84f}, pauseToggleAction(), "pause", single);
    button("chat", launcherTextStatic("touchElement.revampedChat", "Chat"), {0.035f, 0.94f}, keyAction(Key::Return), "chat", single);
    button("aimHotbarPrevious", launcherTextStatic("touchElement.previousSlot", "Previous slot"), {0.82f, 0.49f}, wheelAction(true), "cyclehotbar_left", single, true);
    button("aimHotbarNext", launcherTextStatic("touchElement.nextSlot", "Next slot"), {0.88f, 0.47f}, wheelAction(false), "cyclehotbar_right", single, true);
    button("aimLeftHand", launcherTextStatic("touchElement.revampedLeftHand", "Left hand"), {0.76f, 0.55f}, mouseAction(MouseButton::Left), "leftmouse", MobileTouchPressMode::Hold, true);
    button("aimRightHand", launcherTextStatic("touchElement.revampedRightHand", "Right hand"), {0.74f, 0.67f}, mouseAction(MouseButton::Right), "rightmouse", MobileTouchPressMode::Hold, true);
    button("jump", launcherTextStatic("touchElement.revampedJump", "Jump"), {0.75f, 0.79f}, keyAction(Key::Space), "jump", MobileTouchPressMode::Hold, true);
    MobileTouchAction dash; dash.kind = MobileTouchActionKind::BodyTech;
    button("tech", launcherTextStatic("touchElement.dashBodyTech", "Dash / body tech"), {0.76f, 0.91f}, dash, "bodytech", single, true);
    button("headTech", launcherTextStatic("touchElement.headTech", "Head tech"), {0.95f, 0.54f}, keyAction(Key::F), "headtech", MobileTouchPressMode::Hold, true);
    button("autoAim", launcherTextStatic("touchElement.autoAimShort", "AIM"), {0.85f, 0.38f}, autoAimToggleAction(), "buttonempty", single, true);
    button("interact", launcherTextStatic("touchElement.interact", "E"), {0.96f, 0.68f}, keyAction(Key::E), "buttonempty", single, true);
    button("astrolabe", launcherTextStatic("touchElement.astrolabe", "Wheel"), {0.945f, 0.24f}, actionWheelAction(), "buttonempty", MobileTouchPressMode::Hold, false);
    button("mmWheel", launcherTextStatic("touchElement.mmWheel", "MM"), {0.945f, 0.14f}, manipulatorWheelAction(), "buttonempty", MobileTouchPressMode::Hold, true);
    {
      MobileTouchElement targetWheel;
      targetWheel.id = "targetWheel";
      targetWheel.label = launcherTextStatic("touchElement.targetWheel", "Target Lock");
      targetWheel.kind = MobileTouchElementKind::TargetWheel;
      targetWheel.position = {0.76f, 0.15f};
      targetWheel.size = 1.0f;
      targetWheel.vertical = false;
      targetWheel.hideWhenWindowsOpen = true;
      elements.push_back(std::move(targetWheel));
    }
    // Buttons take priority over the sticks' generous acquisition areas.
    for (bool aim : {false, true}) {
      MobileTouchElement stick;
      stick.id = aim ? "aimJoystick" : "joystick";
      stick.label = aim ? launcherTextStatic("touchElement.aimJoystick", "Aim") : launcherTextStatic("touchElement.move", "Move");
      stick.kind = aim ? MobileTouchElementKind::AimJoystick : MobileTouchElementKind::Joystick;
      stick.position = {aim ? 0.87f : 0.17f, 0.76f};
      stick.size = 1.7f;
      stick.sprite = aim ? "joystick_mouse" : "joystick_move";
      stick.hideWhenWindowsOpen = aim;
      elements.push_back(std::move(stick));
    }
    return elements;
  }
  return {
    {"joystick", launcherTextStatic("touchElement.joystick", "Joystick"), MobileTouchElementKind::Joystick, true, {0.14f, 0.78f}, 1.15f, keyAction(Key::Space), {}, {}, {}, {}},
    {"aimJoystick", launcherTextStatic("touchElement.aimJoystick", "Aim"), MobileTouchElementKind::AimJoystick, true, {0.66f, 0.78f}, 1.15f, noneAction(), {}, {}, {}, {}},
    {"leftHand", launcherTextStatic("touchElement.leftHand", "L"), MobileTouchElementKind::Button, true, {0.30f, 0.16f}, 0.92f, mouseAction(MouseButton::Left), {}, {}, {}, {}},
    {"rightHand", launcherTextStatic("touchElement.rightHand", "R"), MobileTouchElementKind::Button, true, {0.64f, 0.16f}, 0.92f, mouseAction(MouseButton::Right), {}, {}, {}, {}},
    {"jump", launcherTextStatic("touchElement.jump", "J"), MobileTouchElementKind::Button, true, {0.88f, 0.78f}, 1.00f, keyAction(Key::Space), {}, {}, {}, {}},
    {"interact", launcherTextStatic("touchElement.interact", "E"), MobileTouchElementKind::Button, true, {0.76f, 0.73f}, 0.92f, keyAction(Key::E), {}, {}, {}, {}},
    {"pause", launcherTextStatic("touchElement.pause", "ESC"), MobileTouchElementKind::Button, true, {0.10f, 0.15f}, 0.96f, keyAction(Key::Escape), {}, {}, {}, {}},
    {"chat", launcherTextStatic("touchElement.chat", "T"), MobileTouchElementKind::Button, true, {0.83f, 0.90f}, 0.72f, keyAction(Key::Return), {}, {}, {}, {}},
    {"tech", launcherTextStatic("touchElement.tech", "F"), MobileTouchElementKind::Button, true, {0.92f, 0.58f}, 0.86f, keyAction(Key::F), {}, {}, {}, {}},
    {"shift", launcherTextStatic("touchElement.shift", "Shift"), MobileTouchElementKind::Button, false, {0.66f, 0.88f}, 0.82f, keyAction(Key::LShift), {}, {}, {}, {}},
    {"ctrl", launcherTextStatic("touchElement.ctrl", "Ctrl"), MobileTouchElementKind::Button, false, {0.58f, 0.88f}, 0.82f, keyAction(Key::LCtrl), {}, {}, {}, {}},
    {"gyroToggle", launcherTextStatic("touchElement.gyro", "Gyro"), MobileTouchElementKind::Button, false, {0.74f, 0.88f}, 0.82f, gyroToggleAction(), {}, {}, {}, {}, MobileTouchPressMode::SinglePress},
    {"dpad", launcherTextStatic("touchElement.dpad", "D-PAD"), MobileTouchElementKind::DPad, false, {0.16f, 0.74f}, 1.05f, keyAction(Key::Space),
      keyAction(Key::W), keyAction(Key::S), keyAction(Key::A), keyAction(Key::D)},
    {"perfCounter", launcherTextStatic("touchElement.perfCounter", "Perf"), MobileTouchElementKind::PerformanceCounter, false, {0.02f, 0.98f}, 1.0f, noneAction(), {}, {}, {}, {}}
  };
}

std::vector<MobileTouchElement> defaultTouchElements(bool revamped) {
  return defaultTouchElements(revamped ? MobileTouchLayout::Revamped : MobileTouchLayout::Legacy);
}

String touchElementSprite(MobileTouchElement const& element, bool held, unsigned aimMode, unsigned hotbarGroup) {
  if (element.sprite.empty())
    return {};
  String name = element.sprite;
  if (element.action.kind == MobileTouchActionKind::TouchAimModeCycle) {
    char const* modes[] = {"left", "right", "all", "none"};
    name = strf("cyclestick_{}", modes[aimMode % 4]);
  }
  if (element.id == "hotbarGroup")
    name = hotbarGroup % 2 ? "cyclehotbar_2" : "cyclehotbar_1";
  if (element.kind == MobileTouchElementKind::Joystick || element.kind == MobileTouchElementKind::AimJoystick)
    return strf("osbm/controls/{}.png", name);
  return strf("osbm/controls/{} ({}).png", name, held ? 2 : 1);
}

std::vector<MobileGamepadBinding> defaultGamepadBindings() {
  return {
    {ControllerButton::A, "A", true, keyAction(Key::Space), MobileTouchPressMode::Hold},
    {ControllerButton::B, "B", true, keyAction(Key::F), MobileTouchPressMode::Hold},
    {ControllerButton::X, "X", true, keyAction(Key::E), MobileTouchPressMode::Hold},
    {ControllerButton::Y, "Y", true, keyAction(Key::I), MobileTouchPressMode::SinglePress},
    {ControllerButton::LeftShoulder, "LB", true, inventoryWheelAction(), MobileTouchPressMode::Hold},
    {ControllerButton::RightShoulder, "RB", true, actionWheelAction(), MobileTouchPressMode::Hold},
    {ControllerButton::TriggerLeft, "LT", true, mouseAction(MouseButton::Right), MobileTouchPressMode::Hold},
    {ControllerButton::TriggerRight, "RT", true, mouseAction(MouseButton::Left), MobileTouchPressMode::Hold},
    {ControllerButton::Back, "Back", true, keyAction(Key::I), MobileTouchPressMode::Hold},
    {ControllerButton::Start, "Start", true, keyAction(Key::Escape), MobileTouchPressMode::Hold},
    {ControllerButton::Guide, "Guide", false, noneAction(), MobileTouchPressMode::SinglePress},
    {ControllerButton::LeftStick, "L3", true, keyAction(Key::LCtrl), MobileTouchPressMode::Hold},
    {ControllerButton::RightStick, "R3", true, gamepadAimModeToggleAction(), MobileTouchPressMode::SinglePress},
    {ControllerButton::DPadUp, "Up", true, uiNavigationAction(UiNavigationDirection::Up), MobileTouchPressMode::SinglePress},
    {ControllerButton::DPadDown, "Down", true, uiNavigationAction(UiNavigationDirection::Down), MobileTouchPressMode::SinglePress},
    {ControllerButton::DPadLeft, "Left", true, uiNavigationAction(UiNavigationDirection::Left), MobileTouchPressMode::SinglePress},
    {ControllerButton::DPadRight, "Right", true, uiNavigationAction(UiNavigationDirection::Right), MobileTouchPressMode::SinglePress},
    {ControllerButton::Misc1, "Share", false, noneAction(), MobileTouchPressMode::SinglePress},
    {ControllerButton::Paddle1, "P1", false, noneAction(), MobileTouchPressMode::SinglePress},
    {ControllerButton::Paddle2, "P2", false, noneAction(), MobileTouchPressMode::SinglePress},
    {ControllerButton::Paddle3, "P3", false, noneAction(), MobileTouchPressMode::SinglePress},
    {ControllerButton::Paddle4, "P4", false, noneAction(), MobileTouchPressMode::SinglePress},
    {ControllerButton::Touchpad, "Pad", false, noneAction(), MobileTouchPressMode::SinglePress}
  };
}

String elementKindName(MobileTouchElementKind kind) {
  switch (kind) {
    case MobileTouchElementKind::Joystick:
      return "joystick";
    case MobileTouchElementKind::AimJoystick:
      return "aimJoystick";
    case MobileTouchElementKind::DPad:
      return "dpad";
    case MobileTouchElementKind::HotbarSlider:
      return "hotbarSlider";
    case MobileTouchElementKind::TargetWheel:
      return "targetWheel";
    case MobileTouchElementKind::PerformanceCounter:
      return "perfCounter";
    default:
      return "button";
  }
}

MobileTouchElementKind elementKindFromName(String const& name) {
  if (name.equals("joystick", String::CaseInsensitive))
    return MobileTouchElementKind::Joystick;
  if (name.equals("aimJoystick", String::CaseInsensitive) || name.equals("aim", String::CaseInsensitive))
    return MobileTouchElementKind::AimJoystick;
  if (name.equals("dpad", String::CaseInsensitive))
    return MobileTouchElementKind::DPad;
  if (name.equals("hotbarSlider", String::CaseInsensitive) || name.equals("slider", String::CaseInsensitive))
    return MobileTouchElementKind::HotbarSlider;
  if (name.equals("targetWheel", String::CaseInsensitive))
    return MobileTouchElementKind::TargetWheel;
  if (name.equals("perfCounter", String::CaseInsensitive))
    return MobileTouchElementKind::PerformanceCounter;
  return MobileTouchElementKind::Button;
}

List<Key> keysFromTouchAction(MobileTouchAction const& action) {
  if (action.kind == MobileTouchActionKind::Key)
    return {action.key};
  if (action.kind == MobileTouchActionKind::KeyMacro)
    return action.keys;
  return {};
}

JsonArray jsonFromKeys(List<Key> const& keys) {
  JsonArray out;
  for (auto key : keys)
    out.append(KeyNames.getRight(key));
  return out;
}

List<Key> keysFromText(String const& text) {
  List<Key> keys;
  for (auto const& rawToken : text.replace("+", " ").replace(",", " ").replace(";", " ").splitWhitespace()) {
    auto token = rawToken.trim();
    if (token.empty())
      continue;
    if (auto key = KeyNames.maybeLeft(token))
      keys.append(*key);
  }
  return keys;
}

List<Key> keysFromJson(Json const& json) {
  List<Key> keys;
  if (auto array = json.optArray("keys")) {
    for (auto const& keyJson : *array) {
      if (auto key = KeyNames.maybeLeft(keyJson.toString()))
        keys.append(*key);
    }
  }
  return keys;
}

Json jsonFromTouchAction(MobileTouchAction const& action) {
  if (action.kind == MobileTouchActionKind::KeyMacro)
    return JsonObject{{"type", "keys"}, {"keys", jsonFromKeys(action.keys)}, {"sequential", action.macroSequential}};
  if (action.kind == MobileTouchActionKind::MouseButton)
    return JsonObject{{"type", "mouse"}, {"button", MouseButtonNames.getRight(action.mouseButton)}};
  if (action.kind == MobileTouchActionKind::MouseWheelUp)
    return JsonObject{{"type", "wheel"}, {"direction", "up"}};
  if (action.kind == MobileTouchActionKind::MouseWheelDown)
    return JsonObject{{"type", "wheel"}, {"direction", "down"}};
  if (action.kind == MobileTouchActionKind::GyroToggle)
    return JsonObject{{"type", "gyroToggle"}};
  if (action.kind == MobileTouchActionKind::GamepadAimModeToggle)
    return JsonObject{{"type", "gamepadAimModeToggle"}};
  if (action.kind == MobileTouchActionKind::ActionWheel)
    return JsonObject{{"type", "actionWheel"}};
  if (action.kind == MobileTouchActionKind::InventoryWheel)
    return JsonObject{{"type", "inventoryWheel"}};
  if (action.kind == MobileTouchActionKind::UiNavigation)
    return JsonObject{{"type", "uiNavigation"}, {"direction", UiNavigationDirectionNames.getRight(action.uiNavigationDirection)}};
  if (action.kind == MobileTouchActionKind::BodyTech)
    return JsonObject{{"type", "bodyTech"}};
  if (action.kind == MobileTouchActionKind::TouchAimModeCycle)
    return JsonObject{{"type", "touchAimModeCycle"}};
  if (action.kind == MobileTouchActionKind::OverlayVisibilityCycle)
    return JsonObject{{"type", "overlayVisibilityCycle"}};
  if (action.kind == MobileTouchActionKind::AutoAimToggle)
    return JsonObject{{"type", "autoAimToggle"}};
  if (action.kind == MobileTouchActionKind::PauseToggle)
    return JsonObject{{"type", "pauseToggle"}};
  if (action.kind == MobileTouchActionKind::ManipulatorWheel)
    return JsonObject{{"type", "manipulatorWheel"}};
  if (action.kind == MobileTouchActionKind::None)
    return JsonObject{{"type", "none"}};
  return JsonObject{{"type", "key"}, {"key", KeyNames.getRight(action.key)}};
}

MobileTouchAction touchActionFromJson(Json const& json, MobileTouchAction def) {
  auto type = json.getString("type", "key");
  if (type.equals("keys", String::CaseInsensitive) || type.equals("macro", String::CaseInsensitive)) {
    auto keys = keysFromJson(json);
    return keys.empty() ? def : macroAction(keys, json.getBool("sequential", true));
  }
  if (type.equals("mouse", String::CaseInsensitive))
    return mouseAction(MouseButtonNames.valueLeft(json.getString("button", MouseButtonNames.getRight(def.mouseButton)), def.mouseButton));
  if (type.equals("wheel", String::CaseInsensitive))
    return wheelAction(!json.getString("direction", "up").equals("down", String::CaseInsensitive));
  if (type.equals("gyroToggle", String::CaseInsensitive) || type.equals("gyro", String::CaseInsensitive))
    return gyroToggleAction();
  if (type.equals("gamepadAimModeToggle", String::CaseInsensitive) || type.equals("aimModeToggle", String::CaseInsensitive))
    return gamepadAimModeToggleAction();
  if (type.equals("actionWheel", String::CaseInsensitive) || type.equals("wheelMenu", String::CaseInsensitive))
    return actionWheelAction();
  if (type.equals("inventoryWheel", String::CaseInsensitive) || type.equals("inventoryWheelMenu", String::CaseInsensitive))
    return inventoryWheelAction();
  if (type.equals("uiNavigation", String::CaseInsensitive) || type.equals("selection", String::CaseInsensitive))
    return uiNavigationAction(UiNavigationDirectionNames.valueLeft(json.getString("direction", UiNavigationDirectionNames.getRight(def.uiNavigationDirection)), def.uiNavigationDirection));
  if (type == "bodyTech") {
    MobileTouchAction action;
    action.kind = MobileTouchActionKind::BodyTech;
    return action;
  }
  if (type == "touchAimModeCycle" || type == "overlayVisibilityCycle") {
    MobileTouchAction action;
    action.kind = type == "touchAimModeCycle" ? MobileTouchActionKind::TouchAimModeCycle : MobileTouchActionKind::OverlayVisibilityCycle;
    return action;
  }
  if (type.equals("autoAimToggle", String::CaseInsensitive))
    return autoAimToggleAction();
  if (type.equals("pauseToggle", String::CaseInsensitive))
    return pauseToggleAction();
  if (type.equals("manipulatorWheel", String::CaseInsensitive))
    return manipulatorWheelAction();
  if (type.equals("none", String::CaseInsensitive))
    return noneAction();
  auto keyName = json.getString("key", KeyNames.getRight(def.key));
  return keyAction(KeyNames.valueLeft(keyName, def.key));
}

Json jsonFromTouchElement(MobileTouchElement const& element) {
  JsonObject out{
    {"sprite", element.sprite},
    {"hideWhenWindowsOpen", element.hideWhenWindowsOpen},
    {"dragToAim", element.dragToAim},
    {"vertical", element.vertical},
    {"targetWheelStyle", element.targetWheelStyle},
    {"id", element.id},
    {"label", element.label},
    {"kind", elementKindName(element.kind)},
    {"enabled", element.enabled},
    {"position", JsonArray{element.position[0], element.position[1]}},
    {"size", element.size},
    {"pressMode", pressModeName(element.pressMode)},
    {"aimSensitivity", element.aimSensitivity},
    {"preciseAim", element.preciseAim},
    {"action", jsonFromTouchAction(element.action)}
  };
  if (element.kind == MobileTouchElementKind::DPad) {
    out["upAction"] = jsonFromTouchAction(element.upAction);
    out["downAction"] = jsonFromTouchAction(element.downAction);
    out["leftAction"] = jsonFromTouchAction(element.leftAction);
    out["rightAction"] = jsonFromTouchAction(element.rightAction);
  }
  if (element.kind == MobileTouchElementKind::PerformanceCounter)
    out["perfCounterMode"] = perfCounterModeName(element.perfCounterMode);
  return out;
}

MobileTouchElement touchElementFromJson(Json const& json, MobileTouchElement def) {
  def.sprite = json.getString("sprite", def.sprite);
  def.hideWhenWindowsOpen = json.getBool("hideWhenWindowsOpen", def.hideWhenWindowsOpen);
  def.dragToAim = json.getBool("dragToAim", def.dragToAim);
  def.vertical = json.getBool("vertical", def.vertical);
  def.targetWheelStyle = std::clamp((int)json.getInt("targetWheelStyle", def.vertical ? 1 : 0), 0, 2);
  if (def.kind == MobileTouchElementKind::TargetWheel)
    def.vertical = (def.targetWheelStyle == 1);
  def.id = json.getString("id", def.id);
  def.label = json.getString("label", def.label);
  def.kind = elementKindFromName(json.getString("kind", elementKindName(def.kind)));
  def.enabled = json.getBool("enabled", def.enabled);
  def.size = json.getFloat("size", def.size);
  def.pressMode = pressModeFromName(json.getString("pressMode", pressModeName(def.pressMode)), def.pressMode);
  def.aimSensitivity = json.getFloat("aimSensitivity", def.aimSensitivity);
  def.preciseAim = json.getBool("preciseAim", def.preciseAim);
  def.perfCounterMode = perfCounterModeFromName(json.getString("perfCounterMode", perfCounterModeName(def.perfCounterMode)), def.perfCounterMode);
  if (auto pos = json.optArray("position")) {
    if (pos->size() >= 2)
      def.position = Vec2F(pos->get(0).toFloat(), pos->get(1).toFloat());
  }
  def.action = touchActionFromJson(json.get("action", jsonFromTouchAction(def.action)), def.action);
  def.upAction = touchActionFromJson(json.get("upAction", jsonFromTouchAction(def.upAction)), def.upAction);
  def.downAction = touchActionFromJson(json.get("downAction", jsonFromTouchAction(def.downAction)), def.downAction);
  def.leftAction = touchActionFromJson(json.get("leftAction", jsonFromTouchAction(def.leftAction)), def.leftAction);
  def.rightAction = touchActionFromJson(json.get("rightAction", jsonFromTouchAction(def.rightAction)), def.rightAction);
  return def;
}

JsonArray jsonFromTouchElements(std::vector<MobileTouchElement> const& elements) {
  JsonArray out;
  for (auto const& element : elements)
    out.append(jsonFromTouchElement(element));
  return out;
}

std::vector<MobileTouchElement> touchElementsFromConfig(Json const& config) {
  MobileTouchLayout layout = touchLayoutFromName(config.queryString("touch.layout", "revamped"));
  auto elements = defaultTouchElements(layout);
  char const* elementsKey = layout == MobileTouchLayout::Legacy ? "touch.elements"
      : (layout == MobileTouchLayout::Tablet ? "touch.tabletElements" : "touch.revampedElements");
  if (auto saved = config.optQueryArray(elementsKey)) {
    bool hasHotbarSlider = false;
    if (layout == MobileTouchLayout::Tablet) {
      for (auto const& entry : *saved) {
        if (entry.getString("id", "") == "hotbarSlider") {
          hasHotbarSlider = true;
          break;
        }
      }
    }
    auto nearPos = [](Vec2F a, Vec2F b) {
      return std::abs(a[0] - b[0]) < 0.008f && std::abs(a[1] - b[1]) < 0.008f;
    };
    for (auto const& savedElementJson : *saved) {
      String id = savedElementJson.getString("id", "");
      if (layout == MobileTouchLayout::Tablet && !hasHotbarSlider && (id == "hotbarPrevious" || id == "hotbarNext"))
        continue;
      bool merged = false;
      for (auto& element : elements) {
        if (element.id == id) {
          Vec2F updatedDefaultPos = element.position;
          float updatedDefaultSize = element.size;
          element = touchElementFromJson(savedElementJson, element);
          if (id == "pause" && element.action.kind == MobileTouchActionKind::Key && element.action.key == Key::Escape)
            element.action = pauseToggleAction();
          if (id == "freelook" && savedElementJson.isType(Json::Type::Object) && !savedElementJson.contains("dragToAim"))
            element.dragToAim = true;
          if (layout == MobileTouchLayout::Tablet && !hasHotbarSlider) {
            if ((id == "pause" && nearPos(element.position, {0.032f, 0.16f}))
                || (id == "hideUI" && nearPos(element.position, {0.032f, 0.26f}))
                || (id == "chat" && nearPos(element.position, {0.032f, 0.36f}))
                || (id == "hotbarGroup" && nearPos(element.position, {0.195f, 0.45f}))
                || (id == "shift" && nearPos(element.position, {0.055f, 0.57f}))
                || (id == "freelook" && nearPos(element.position, {0.135f, 0.54f}))) {
              element.position = updatedDefaultPos;
              element.size = updatedDefaultSize;
            }
          }
          merged = true;
          break;
        }
      }
      if (!merged && !id.empty()) {
        auto element = touchElementFromJson(savedElementJson, MobileTouchElement{});
        if (id == "freelook" && savedElementJson.isType(Json::Type::Object) && !savedElementJson.contains("dragToAim"))
          element.dragToAim = true;
        elements.push_back(std::move(element));
      }
    }
  }
  return elements;
}

String gamepadStickModeName(MobileGamepadStickMode mode) {
  switch (mode) {
    case MobileGamepadStickMode::Aim:
      return "aim";
    default:
      return "movement";
  }
}

MobileGamepadStickMode gamepadStickModeFromName(String const& name, MobileGamepadStickMode def) {
  if (name.equals("aim", String::CaseInsensitive) || name.equals("cameraAim", String::CaseInsensitive) || name.equals("camera", String::CaseInsensitive))
    return MobileGamepadStickMode::Aim;
  if (name.equals("movement", String::CaseInsensitive) || name.equals("move", String::CaseInsensitive))
    return MobileGamepadStickMode::Movement;
  return def;
}

String directTouchGestureModeName(DirectTouchGestureMode mode) {
  switch (mode) {
    case DirectTouchGestureMode::Touchpad:
      return "touchpad";
    default:
      return "touchscreen";
  }
}

DirectTouchGestureMode directTouchGestureModeFromName(String const& name, DirectTouchGestureMode def) {
  if (name.equals("touchpad", String::CaseInsensitive))
    return DirectTouchGestureMode::Touchpad;
  if (name.equals("touchscreen", String::CaseInsensitive))
    return DirectTouchGestureMode::Touchscreen;
  return def;
}

Json jsonFromGamepadStick(MobileGamepadStickConfig const& stick) {
  return JsonObject{
    {"enabled", stick.enabled},
    {"mode", gamepadStickModeName(stick.mode)},
    {"preciseAim", stick.preciseAim},
    {"deadzone", stick.deadzone},
    {"sensitivity", stick.sensitivity},
    {"invertX", stick.invertX},
    {"invertY", stick.invertY}
  };
}

MobileGamepadStickConfig gamepadStickFromJson(Json const& json, MobileGamepadStickConfig def) {
  def.enabled = json.getBool("enabled", def.enabled);
  def.mode = gamepadStickModeFromName(json.getString("mode", gamepadStickModeName(def.mode)), def.mode);
  def.preciseAim = json.getBool("preciseAim", def.preciseAim);
  def.deadzone = json.getFloat("deadzone", def.deadzone);
  def.sensitivity = json.getFloat("sensitivity", def.sensitivity);
  def.invertX = json.getBool("invertX", def.invertX);
  def.invertY = json.getBool("invertY", def.invertY);
  return def;
}

MobileGamepadConfig gamepadConfigFromConfig(Json const& config) {
  MobileGamepadConfig out;
  out.enabled = config.queryBool("gamepad.enabled", true);
  out.triggerThreshold = config.queryFloat("gamepad.triggerThreshold", 0.45f);
  out.leftStick = gamepadStickFromJson(config.query("gamepad.leftStick", JsonObject()), out.leftStick);
  out.rightStick = gamepadStickFromJson(config.query("gamepad.rightStick", JsonObject()), out.rightStick);
  return out;
}

JsonArray jsonFromGamepadBindings(std::vector<MobileGamepadBinding> const& bindings) {
  JsonArray out;
  for (auto const& binding : bindings) {
    out.append(JsonObject{
      {"button", ControllerButtonNames.getRight(binding.button)},
      {"label", binding.label},
      {"enabled", binding.enabled},
      {"action", jsonFromTouchAction(binding.action)},
      {"pressMode", pressModeName(binding.pressMode)}
    });
  }
  return out;
}

MobileGamepadBinding gamepadBindingFromJson(Json const& json, MobileGamepadBinding def) {
  def.button = ControllerButtonNames.valueLeft(json.getString("button", ControllerButtonNames.getRight(def.button)), def.button);
  def.label = json.getString("label", def.label);
  def.enabled = json.getBool("enabled", def.enabled);
  def.action = touchActionFromJson(json.get("action", jsonFromTouchAction(def.action)), def.action);
  def.pressMode = pressModeFromName(json.getString("pressMode", pressModeName(def.pressMode)), def.pressMode);

  auto migrateKeySinglePressDefaultToHold = [&](ControllerButton button, Key key) {
    if (def.button == button && def.pressMode == MobileTouchPressMode::SinglePress && def.action.kind == MobileTouchActionKind::Key && def.action.key == key)
      def.pressMode = MobileTouchPressMode::Hold;
  };
  migrateKeySinglePressDefaultToHold(ControllerButton::A, Key::Space);
  migrateKeySinglePressDefaultToHold(ControllerButton::B, Key::Escape);
  migrateKeySinglePressDefaultToHold(ControllerButton::X, Key::E);
  migrateKeySinglePressDefaultToHold(ControllerButton::Back, Key::I);
  migrateKeySinglePressDefaultToHold(ControllerButton::Start, Key::Escape);

  if (def.button == ControllerButton::B && def.action.kind == MobileTouchActionKind::Key && def.action.key == Key::Escape) {
    def.action = keyAction(Key::F);
    def.pressMode = MobileTouchPressMode::Hold;
  }

  if (def.button == ControllerButton::Y && def.action.kind == MobileTouchActionKind::Key && def.action.key == Key::Q) {
    def.action = actionWheelAction();
    def.pressMode = MobileTouchPressMode::Hold;
  }

  if (def.button == ControllerButton::Y && def.action.kind == MobileTouchActionKind::ActionWheel) {
    def.action = keyAction(Key::I);
    def.pressMode = MobileTouchPressMode::SinglePress;
  }

  if (def.button == ControllerButton::LeftShoulder && def.action.kind == MobileTouchActionKind::MouseWheelUp) {
    def.action = inventoryWheelAction();
    def.pressMode = MobileTouchPressMode::Hold;
  }

  if (def.button == ControllerButton::RightShoulder && def.action.kind == MobileTouchActionKind::MouseWheelDown) {
    def.action = actionWheelAction();
    def.pressMode = MobileTouchPressMode::Hold;
  }

  auto migrateDPadMovementDefault = [&](ControllerButton button, Key key, UiNavigationDirection direction) {
    if (def.button == button && def.pressMode == MobileTouchPressMode::Hold && def.action.kind == MobileTouchActionKind::Key && def.action.key == key) {
      def.action = uiNavigationAction(direction);
      def.pressMode = MobileTouchPressMode::SinglePress;
    }
  };
  migrateDPadMovementDefault(ControllerButton::DPadUp, Key::W, UiNavigationDirection::Up);
  migrateDPadMovementDefault(ControllerButton::DPadDown, Key::S, UiNavigationDirection::Down);
  migrateDPadMovementDefault(ControllerButton::DPadLeft, Key::A, UiNavigationDirection::Left);
  migrateDPadMovementDefault(ControllerButton::DPadRight, Key::D, UiNavigationDirection::Right);
  return def;
}

std::vector<MobileGamepadBinding> gamepadBindingsFromConfig(Json const& config) {
  auto bindings = defaultGamepadBindings();
  if (auto saved = config.optQueryArray("gamepad.bindings")) {
    for (auto const& savedBindingJson : *saved) {
      auto button = ControllerButtonNames.maybeLeft(savedBindingJson.getString("button", ""));
      if (!button)
        continue;

      bool merged = false;
      for (auto& binding : bindings) {
        if (binding.button == *button) {
          binding = gamepadBindingFromJson(savedBindingJson, binding);
          merged = true;
          break;
        }
      }
      if (!merged)
        bindings.push_back(gamepadBindingFromJson(savedBindingJson, MobileGamepadBinding{}));
    }
  }
  return bindings;
}

class MobileTouchInputAdapter::Impl {
public:
  explicit Impl(Vec2U* windowSize, Vec2U* renderCanvasSize = nullptr, float* displayScale = nullptr, SafeAreaInsets* safeArea = nullptr)
    : m_windowSize(windowSize), m_renderCanvasSize(renderCanvasSize), m_displayScalePtr(displayScale), m_safeAreaPtr(safeArea) {}

  void setConfig(MobileTouchConfig config) {
    if (!m_gyroAvailable)
      config.gyroEnabled = false;
    if (!config.directTouchGestures && m_config.directTouchGestures)
      cancelDirectTouchGestures();
    if (config.gyroEnabled && !m_config.gyroEnabled) {
      m_gyroRuntimeEnabled = true;
      m_lastGyroFrameMs = 0;
    } else if (!config.gyroEnabled) {
      m_gyroRuntimeEnabled = false;
      m_lastGyroFrameMs = 0;
      m_hasGyroInput = false;
    }
    m_autoAimActive = config.autoAimAssist;
    m_config = config;
  }

  void setGameplayActive(bool active) {
    if (m_gameplayActive != active) {
      cancelAll();
      m_overlayVisibility = 0;
    }
    m_gameplayActive = active;
  }

  void setHudVisibilityHandler(std::function<void(bool)> handler) { m_hudVisibilityHandler = std::move(handler); }

  void setPauseToggleHandler(std::function<void()> handler) { m_pauseToggleHandler = std::move(handler); }

  void setManipulatorWheelHandler(std::function<void(bool, bool, bool, Vec2F const&, Vec2F const&)> handler) {
    m_manipulatorWheelHandler = std::move(handler);
  }

  void setHapticHandler(std::function<void(int, int)> handler) {
    m_hapticHandler = std::move(handler);
  }

  bool autoAimRuntimeActive() const {
    return m_autoAimActive;
  }

  void pulseHaptic(int durationMs, int baseAmp, int64_t minGapMs = 18) {
    if (!m_config.hapticsEnabled || !m_hapticHandler)
      return;
    int64_t now = Time::monotonicMilliseconds();
    if (now - m_lastHapticMs < minGapMs)
      return;
    m_lastHapticMs = now;
    float mult = std::clamp(m_config.hapticStrength, 0.2f, 3.0f);
    int scaledMs = std::clamp((int)std::round((float)durationMs * std::clamp(0.70f + 0.45f * mult, 0.55f, 2.1f)), 8, 260);
    int scaledAmp = std::clamp((int)std::round((float)baseAmp * mult), 1, 255);
    m_hapticHandler(scaledMs, scaledAmp);
  }

  void snapCursorToGamePos(Vec2F const& gameCanvasPos) {
    Vec2F canvas = canvasSize();
    Vec2F screenPos = toScreenSpace(gameCanvasPos);
    screenPos[0] = std::clamp(screenPos[0], 16.0f, std::max(16.0f, canvas[0] - 16.0f));
    screenPos[1] = std::clamp(screenPos[1], 16.0f, std::max(16.0f, canvas[1] - 16.0f));
    int64_t now = Time::monotonicMilliseconds();
    m_manualAimUntilMs = now + 1200;
    m_cursorSnapHighlightUntilMs = now + 650;
    if (m_primaryHeld && m_config.directTouchGestureMode == DirectTouchGestureMode::Touchpad)
      m_primaryTouchPos = screenPos;
    m_pendingSnapScreenPos = screenPos;
    m_hasPendingSnapScreenPos = true;
  }

  void setTextureLoader(std::function<uintptr_t(String const&)> loader) {
    m_textureLoader = std::move(loader);
  }

  void setHotbarGroup(unsigned group) { m_hotbarGroup = group; }
  void setHotbarSlot(int slot) {
    if (m_hotbarSliderElementId.empty())
      m_hotbarSlot = (slot >= 0 && slot < 6) ? slot : -1;
  }
  void setFacingLeft(bool left) { m_facingLeft = left; }
  void setCombatState(MobileCombatState const& state) {
    bool wasBg = m_combatState.buildPlaceBackground;
    m_combatState = state;
    if (!state.buildingItemEquipped) {
      setMouseOwner("directBuildPaint", MouseButton::Left, false);
      setMouseOwner("directBuildPaint", MouseButton::Right, false);
    } else if (state.buildPlaceBackground != wasBg
        && (m_mouseActionOwners.contains("directBuildPaint:MouseLeft") || m_mouseActionOwners.contains("directBuildPaint:MouseRight"))) {
      setMouseOwner("directBuildPaint", MouseButton::Left, false);
      setMouseOwner("directBuildPaint", MouseButton::Right, false);
      setMouseOwner("directBuildPaint", state.buildPlaceBackground ? MouseButton::Right : MouseButton::Left, true);
    }
  }
  void setHudHitTest(std::function<bool(Vec2F const&)> test) { m_hudHitTest = std::move(test); }
  void setUiScrollHitTest(std::function<bool(Vec2F const&)> test) { m_uiScrollHitTest = std::move(test); }
  void setInteractTapHandler(std::function<bool(Vec2F const&)> handler) { m_interactTapHandler = std::move(handler); }

  void setInterfaceObstructed(bool obstructed) {
    if (obstructed != m_interfaceObstructed && m_config.revamped) {
      if (obstructed) {
        setKeyOwner("touchBodyTech", m_dashKey, false);
        setMouseOwner("autoAttack", MouseButton::Left, false);
        setMouseOwner("autoAttackRight", MouseButton::Right, false);
        m_dashActive = false;
        m_hotbarSliderElementId.clear();
        m_manualAimUntilMs = 0;
      }
      // A latched walk/precision key must not turn inventory taps into shift
      // clicks. Keep the visible toggle's preference and resume on closing.
      for (auto const& id : m_toggledElements.values()) {
        if (auto element = findElement(id)) {
          setAction(element->action, id, !obstructed);
          if (obstructed && element->hideWhenWindowsOpen)
            m_toggledElements.remove(id);
        }
      }
      List<uint64_t> fingers;
      for (auto const& pair : m_fingers.pairs()) {
        auto element = findElement(pair.second.elementId);
        bool keepWheel = (pair.second.role == FingerRole::ActionButton && isWheelAction(pair.second.action));
        if (!keepWheel && (!element || (obstructed && element->hideWhenWindowsOpen)))
          fingers.append(pair.first);
      }
      for (auto finger : fingers)
        cancelFinger(finger);
    }
    m_interfaceObstructed = obstructed;
  }

  void setGyroAvailable(bool available) {
    m_gyroAvailable = available;
    if (!m_gyroAvailable) {
      m_config.gyroEnabled = false;
      m_gyroRuntimeEnabled = false;
      m_lastGyroFrameMs = 0;
      m_hasGyroInput = false;
    }
  }

  void setElements(std::vector<MobileTouchElement> elements) {
    cancelAll();
    m_elements = std::move(elements);
  }

  void beginFrame() {
    ++m_inputFrame;
    m_generatedEvents.clear();
    if (m_gameplayActive && !overlayEnabled())
      cancelAll();
  }

  void endFrame() {
    if (!overlayEnabled())
      return;
    emitActionEdges();
    updateAimAttack();
  }

  void appendGeneratedEvents(List<InputEvent>& outEvents) {
    outEvents.appendAll(m_generatedEvents);
    m_generatedEvents.clear();
  }

  bool gyroSensorRequested() const {
    return m_gyroAvailable && m_config.gyroEnabled;
  }

  void setGyroInput(std::array<float, 3> const& data, bool hasData, SDL_DisplayOrientation orientation) {
    if (!m_config.gyroEnabled) {
      m_hasGyroInput = false;
      return;
    }

    if (hasData) {
      m_gyroInput = data;
      m_hasGyroInput = true;
      m_lastGyroInputMs = Time::monotonicMilliseconds();
    }
    m_gyroOrientation = orientation;
  }

  bool processSdlEvent(SDL_Event const& event) {
    if (m_gameplayActive && !overlayEnabled())
      return false;

    if (event.type != SDL_EVENT_FINGER_DOWN
        && event.type != SDL_EVENT_FINGER_UP
        && event.type != SDL_EVENT_FINGER_MOTION
        && event.type != SDL_EVENT_FINGER_CANCELED) {
      return false;
    }

    // The host forwards external mouse events in menus. Translating SDL's
    // synthesized fingers from that mouse would duplicate its clicks.
    if (!m_gameplayActive && event.tfinger.touchID == SDL_MOUSE_TOUCHID)
      return false;

    Vec2F pos = toScreen(event.tfinger.x, event.tfinger.y);
    uint64_t finger = event.tfinger.fingerID;

    if (event.type == SDL_EVENT_FINGER_DOWN)
      assignFinger(finger, pos);
    else if (event.type == SDL_EVENT_FINGER_MOTION)
      updateFinger(finger, pos);
    else if (event.type == SDL_EVENT_FINGER_CANCELED)
      cancelFinger(finger);
    else
      releaseFinger(finger, pos);

    return true;
  }

  void cancelAll() {
    clearPulsedActions();
    m_macroEvents.clear();
    setMouseOwner("directBuildPaint", MouseButton::Left, false);
    setMouseOwner("directBuildPaint", MouseButton::Right, false);
    if (m_manipulatorWheelActive) {
      if (m_manipulatorWheelHandler)
        m_manipulatorWheelHandler(false, false, true, {}, m_manipulatorWheelAnchor);
      m_manipulatorWheelActive = false;
      m_manipulatorWheelAnchor = {};
    }

    for (auto const& pair : m_keyHoldCounts.pairs()) {
      if (pair.second > 0)
        emitEvent(KeyUpEvent{pair.first});
    }
    for (auto const& pair : m_mouseHoldCounts.pairs()) {
      if (pair.second > 0) {
        syncVirtualAimCursor(false, m_config.joystickAimCursorEnabled);
        emitEvent(MouseButtonUpEvent{pair.first, mouseActionPosition()});
      }
    }

    m_fingers.clear();
    m_heldElements.clear();
    m_toggledElements.clear();
    m_dpadHeld.clear();
    m_nextDPadWheelMs.clear();
    m_nextActionRepeatMs.clear();
    m_keyActionOwners.clear();
    m_keyHoldCounts.clear();
    m_mouseActionOwners.clear();
    m_mouseHoldCounts.clear();

    m_joystickActive = false;
    m_joystickFinger = 0;
    m_joystickElementId.clear();
    m_moveVec = {};
    m_dashActive = false;
    m_aimJoystickActive = false;
    m_aimJoystickFinger = 0;
    m_aimJoystickElementId.clear();
    m_aimVec = {};
    m_lastAimFrameMs = 0;

    if (m_primaryMouseHeld)
      releaseDirectGestureAction(m_config.directTouchSingleAction, DirectTouchSingleOwner);
    if (m_secondaryMouseHeld)
      releaseDirectGestureAction(m_config.directTouchTwoFingerAction, DirectTouchTwoFingerOwner);

    m_primaryHeld = false;
    m_primaryMouseHeld = false;
    m_aimFinger = 0;
    m_primaryPausedForSecondary = false;

    m_secondaryHeld = false;
    m_secondaryMouseHeld = false;
    m_secondaryFinger = 0;
    m_hotbarSliderElementId.clear();
    m_manualAimUntilMs = 0;
    m_autoAttackSuppressUntilMs = 0;
    m_autoAttackMouseHeld = false;
    m_autoAttackRightHeld = false;
    m_smoothedLockScreenPos = {};
    m_hasSmoothedLockPos = false;
    m_chargeCycleStartMs = 0;
    m_aimSemiCycleStartMs = 0;
  }

  static String perfCounterText(PerformanceCounterMode mode, float fps) {
    String text = strf("{:.0f} FPS", fps);
    if (mode == PerformanceCounterMode::Memory) {
      // memoryUsageCached() rate-limits the OS query, so this is safe to build
      // every frame.
      auto usage = memoryUsageCached();
      auto mb = [](uint64_t bytes) { return bytes / (1024 * 1024); };
      if (!usage.valid())
        text += "\nRAM n/a";
      else if (usage.budget)
        text += strf("\nRAM {}/{}MB ({:.0f}%)", mb(usage.used), mb(usage.budget), usage.fraction() * 100.0f);
      else
        text += strf("\nRAM {}MB", mb(usage.used));
      text += strf("\nimg {}MB tex {}MB",
          mb(memoryAccountBytes(MemoryCategory::AssetCache)),
          mb(memoryAccountBytes(MemoryCategory::TextureAtlas)));
      return text;
    }
    if (mode == PerformanceCounterMode::Detailed) {
      // Reuses the same per-frame stats the vanilla debug HUD (F3-style
      // overlay, see MainInterface::renderDebug) already computes every
      // frame via LogMap::set -- no new instrumentation needed, just read
      // it back. Falls back to just the FPS line if a key isn't populated
      // yet (e.g. the very first frames, or before a world is loaded).
      auto appendIfPresent = [&text](String const& key) {
        String value = LogMap::getValue(key);
        if (!value.empty())
          text += strf("\n{}", value);
      };
      appendIfPresent("client_update_rate");
      appendIfPresent("client_render_world_total");
      appendIfPresent("client_render_interface");
    }
    return text;
  }

  void drawOverlay(float fps) {
    if (!overlayEnabled())
      return;

    // At least one enabled PerformanceCounter element needs LogMap populated
    // for its "Detailed" tier; LogMap::set() calls are near-free early-outs
    // elsewhere in the engine when nothing observes the map, so only pay for
    // it while a detailed counter is actually on screen.
    bool wantsDetailedPerf = false;
    for (auto const& element : m_elements) {
      if (element.enabled && element.kind == MobileTouchElementKind::PerformanceCounter
          && element.perfCounterMode == PerformanceCounterMode::Detailed) {
        wantsDetailedPerf = true;
        break;
      }
    }
    LogMap::setObserved(wantsDetailedPerf);

    float radius = controlRadius();

    Vec2F drawScale = physicalToDrawScale();
    float radiusScale = std::max(1.0f, std::min(drawScale[0], drawScale[1]));
    // Convert canvas-pixel positions to ImGui window coordinates.
    // Safe-area insets are in physical pixels; divide by drawScale to get ImGui
    // units and add as an offset so buttons are placed inside the safe area.
    float saOffX = m_safeAreaPtr ? (float)m_safeAreaPtr->left / drawScale[0] : 0.0f;
    float saOffY = m_safeAreaPtr ? (float)m_safeAreaPtr->top  / drawScale[1] : 0.0f;
    auto ip = [drawScale, saOffX, saOffY](Vec2F const& v) {
      return ImVec2(saOffX + v[0] / drawScale[0], saOffY + v[1] / drawScale[1]);
    };

    ImDrawList* draw = ImGui::GetForegroundDrawList();

    // Always-visible contrast, using Minecraft's crosshair technique: the button
    // geometry is drawn with an inversion (difference) blend so each stroke shows
    // as the photographic negative of whatever is behind it and can never wash
    // out against a matching background. The opacity setting is remapped to a
    // contrast "strength": at full strength the source is pure white (result =
    // 1 - background); as it drops, the source fades toward mid-grey, where the
    // inversion result approaches the background and the overlay fades away.
    // (The inversion blend keys off source RGB, ignoring alpha coverage, so it
    // suits solid shapes; text is handled separately with an outline below.)
    float op = std::clamp(m_config.opacity, 0.0f, 1.0f);
    auto contrast = [op](float c) { return 0.5f + (c - 0.5f) * op; };
    auto contrastColor = [&contrast](float r, float g, float b) {
      return IM_COL32((int)std::lround(contrast(r) * 255.0f),
                      (int)std::lround(contrast(g) * 255.0f),
                      (int)std::lround(contrast(b) * 255.0f), 255);
    };
    ImU32 base = contrastColor(1.0f, 1.0f, 1.0f);
    ImU32 fill = contrastColor(0.31f, 0.63f, 1.0f);
    float thickness = std::max(1.0f, m_config.outlineThickness);

    // Text can't share the inversion blend (font coverage is stored in alpha, so
    // inverting by RGB would flip whole glyph quads). Labels instead get a dark
    // outline behind a light glyph so they stay legible on any background.
    ImU32 labelColor = IM_COL32(255, 255, 255, (int)(230.0f * op));
    ImU32 labelOutline = IM_COL32(0, 0, 0, (int)(210.0f * op));

    std::vector<OverlayLabel> labels;

    // Shape pass: switch to the inversion blend for the button geometry, then
    // restore ImGui's default blend state afterwards.
    draw->AddCallback(applyContrastBlendCallback, nullptr);

    for (auto const& element : m_elements) {
      if (!elementVisible(element))
        continue;
      if (element.kind == MobileTouchElementKind::HotbarSlider || element.kind == MobileTouchElementKind::TargetWheel)
        continue;

      if (m_config.revamped && m_textureLoader && !element.sprite.empty()
          && m_textureLoader(touchElementSprite(element)))
        continue;
      Vec2F center = elementCenter(element);
      float elementRadius = radius * std::clamp(element.size, 0.45f, 2.4f);
      float drawRadius = elementRadius / radiusScale;

      if (element.kind == MobileTouchElementKind::Joystick) {
        Vec2F stickBase = (m_config.floatingJoysticks && m_joystickActive && m_joystickElementId == element.id) ? m_joystickOrigin : center;
        draw->AddCircle(ip(stickBase), drawRadius, base, 48, thickness);
        if (m_joystickActive && m_joystickElementId == element.id)
          draw->AddCircleFilled(ip(m_joystickCurrent), drawRadius * 0.45f, fill, 32);
      } else if (element.kind == MobileTouchElementKind::AimJoystick) {
        Vec2F stickBase = (m_config.floatingJoysticks && m_aimJoystickActive && m_aimJoystickElementId == element.id) ? m_aimJoystickOrigin : center;
        draw->AddCircle(ip(stickBase), drawRadius, base, 48, thickness);
        if (m_aimJoystickActive && m_aimJoystickElementId == element.id)
          draw->AddCircleFilled(ip(m_aimJoystickCurrent), drawRadius * 0.35f, fill, 32);
      } else if (element.kind == MobileTouchElementKind::DPad) {
        drawDPad(draw, ip(center), drawRadius, element.id, base, fill, thickness, labels);
      } else if (element.kind == MobileTouchElementKind::PerformanceCounter) {
        // Passive display, not a touch target: no shape, just queued text
        // drawn in the un-blended text pass below (same as other labels).
        String text = perfCounterText(element.perfCounterMode, fps);
        ImVec2 pos = ip(center);
        ImVec2 size = ImGui::CalcTextSize(text.utf8Ptr());
        ImVec2 screen = ImGui::GetIO().DisplaySize;
        pos.x = std::clamp(pos.x, 1.0f, std::max(1.0f, screen.x - size.x - 1.0f));
        pos.y = std::clamp(pos.y, 1.0f, std::max(1.0f, screen.y - size.y - 1.0f));
        labels.push_back({pos, text});
      } else {
        bool held = heldElement(element.id)
            || (element.action.kind == MobileTouchActionKind::GyroToggle && m_gyroAvailable && m_config.gyroEnabled && m_gyroRuntimeEnabled)
            || (element.action.kind == MobileTouchActionKind::AutoAimToggle && m_autoAimActive);
        drawButton(draw, ip(center), drawRadius * 0.55f, held, element.label.utf8Ptr(), base, fill, thickness, labels);
      }
    }

    // Restore the default alpha blend before drawing text on top of the shapes.
    draw->AddCallback(ImDrawCallback_ResetRenderState, nullptr);

    if (m_config.revamped && m_textureLoader) {
      auto sprite = [&](String const& path, Vec2F const& center, float halfSize) {
        if (auto texture = m_textureLoader(path)) {
          draw->AddImage((ImTextureID)texture, ip(center - Vec2F::filled(halfSize)),
              ip(center + Vec2F::filled(halfSize)), ImVec2(0, 1), ImVec2(1, 0),
              IM_COL32(255, 255, 255, (int)(255 * op)));
        }
      };
      for (bool stickPass : {true, false}) {
        for (auto const& element : m_elements) {
          if (!elementVisible(element) || element.sprite.empty() || element.kind == MobileTouchElementKind::TargetWheel)
            continue;
          Vec2F center = elementCenter(element);
          float r = radius * std::clamp(element.size, 0.45f, 2.4f);
          bool stick = element.kind == MobileTouchElementKind::Joystick || element.kind == MobileTouchElementKind::AimJoystick;
          if (stick != stickPass)
            continue;
          if (stick) {
            Vec2F stickBase = center;
            if (m_config.floatingJoysticks) {
              if (element.kind == MobileTouchElementKind::Joystick && m_joystickActive && element.id == m_joystickElementId)
                stickBase = m_joystickOrigin;
              else if (element.kind == MobileTouchElementKind::AimJoystick && m_aimJoystickActive && element.id == m_aimJoystickElementId)
                stickBase = m_aimJoystickOrigin;
            }
            sprite("osbm/controls/joystick_base.png", stickBase, r);
            if (element.kind == MobileTouchElementKind::Joystick && m_joystickActive && element.id == m_joystickElementId)
              center = m_joystickCurrent;
            if (element.kind == MobileTouchElementKind::AimJoystick && m_aimJoystickActive && element.id == m_aimJoystickElementId)
              center = m_aimJoystickCurrent;
          }
          bool isAutoAimBtn = element.action.kind == MobileTouchActionKind::AutoAimToggle;
          bool activeState = heldElement(element.id)
              || (isAutoAimBtn && m_autoAimActive);
          float halfSprite = r * (stick ? 0.42f : 0.62f);
          sprite(touchElementSprite(element, activeState, m_touchAimMode, m_hotbarGroup), center, halfSprite);
          if (isAutoAimBtn) {
            ImVec2 bMin = ip(center - Vec2F::filled(halfSprite));
            ImVec2 bMax = ip(center + Vec2F::filled(halfSprite));
            if (m_autoAimActive) {
              draw->AddRectFilled(bMin, bMax, IM_COL32(255, 198, 64, (int)(52.0f * op)), 4.0f);
              draw->AddRect(bMin, bMax, IM_COL32(255, 214, 78, (int)(245.0f * op)), 4.0f, 0, std::max(2.2f, thickness / radiusScale));
            } else {
              draw->AddRectFilled(bMin, bMax, IM_COL32(12, 16, 22, (int)(95.0f * op)), 4.0f);
              draw->AddRect(bMin, bMax, IM_COL32(130, 140, 152, (int)(175.0f * op)), 4.0f, 0, std::max(1.2f, thickness * 0.7f / radiusScale));
            }
          }
          if (element.sprite == "buttonempty") {
            auto pos = ip(center);
            auto size = ImGui::CalcTextSize(element.label.utf8Ptr());
            labels.push_back({ImVec2(pos.x - size.x / 2, pos.y - size.y / 2), element.label});
          }
        }
      }
    }

    for (auto const& element : m_elements) {
      if (!elementVisible(element) || element.kind != MobileTouchElementKind::HotbarSlider)
        continue;
      Vec2F rMin, rMax;
      hotbarSliderRect(element, rMin, rMax);
      ImVec2 p0 = ip(rMin);
      ImVec2 p1 = ip(rMax);
      float pillSpan = element.vertical ? std::max(1.0f, p1.x - p0.x) : std::max(1.0f, p1.y - p0.y);
      float rounding = pillSpan * 0.36f;
      draw->AddRectFilled(p0, p1, IM_COL32(14, 20, 30, (int)(200.0f * op)), rounding);
      draw->AddRect(p0, p1, IM_COL32(226, 238, 250, (int)(210.0f * op)), rounding, 0, std::max(1.5f, thickness * 0.9f / radiusScale));
      for (int slot = 0; slot < 6; ++slot) {
        float t0 = (float)slot / 6.0f;
        float t1 = (float)(slot + 1) / 6.0f;
        ImVec2 s0 = element.vertical ? ImVec2(p0.x, p0.y + (p1.y - p0.y) * t0) : ImVec2(p0.x + (p1.x - p0.x) * t0, p0.y);
        ImVec2 s1 = element.vertical ? ImVec2(p1.x, p0.y + (p1.y - p0.y) * t1) : ImVec2(p0.x + (p1.x - p0.x) * t1, p1.y);
        if (slot > 0) {
          if (element.vertical)
            draw->AddLine(ImVec2(p0.x + 6.0f, s0.y), ImVec2(p1.x - 6.0f, s0.y), IM_COL32(190, 210, 230, (int)(90.0f * op)), 1.0f);
          else
            draw->AddLine(ImVec2(s0.x, p0.y + 6.0f), ImVec2(s0.x, p1.y - 6.0f), IM_COL32(190, 210, 230, (int)(90.0f * op)), 1.0f);
        }
        bool active = (m_hotbarSlot == slot);
        if (active) {
          float pad = 2.5f;
          draw->AddRectFilled(ImVec2(s0.x + pad, s0.y + pad), ImVec2(s1.x - pad, s1.y - pad),
              IM_COL32(52, 184, 232, (int)(155.0f * op)), rounding * 0.72f);
          draw->AddRect(ImVec2(s0.x + pad, s0.y + pad), ImVec2(s1.x - pad, s1.y - pad),
              IM_COL32(138, 246, 255, (int)(245.0f * op)), rounding * 0.72f, 0, std::max(1.8f, thickness / radiusScale));
        }
        String slotText = strf("{}", slot + 1);
        ImVec2 textSize = ImGui::CalcTextSize(slotText.utf8Ptr());
        labels.push_back({ImVec2((s0.x + s1.x - textSize.x) * 0.5f, (s0.y + s1.y - textSize.y) * 0.5f), std::move(slotText)});
      }
      if (m_hotbarSliderElementId == element.id && m_hotbarSlot >= 0 && m_hotbarSlot < 6) {
        float tc = ((float)m_hotbarSlot + 0.5f) / 6.0f;
        float bubHalfW = std::max(24.0f, ImGui::GetFontSize() * 1.1f);
        float bubHalfH = std::max(14.0f, ImGui::GetFontSize() * 0.75f);
        ImVec2 bc;
        if (element.vertical) {
          bool dockRight = element.position[0] > 0.5f;
          bc = ImVec2(dockRight ? (p0.x - 16.0f - bubHalfW) : (p1.x + 16.0f + bubHalfW), p0.y + (p1.y - p0.y) * tc);
        } else {
          bc = ImVec2(p0.x + (p1.x - p0.x) * tc, p0.y - 14.0f - bubHalfH);
        }
        draw->AddRectFilled(ImVec2(bc.x - bubHalfW, bc.y - bubHalfH), ImVec2(bc.x + bubHalfW, bc.y + bubHalfH),
            IM_COL32(16, 28, 42, (int)(238.0f * op)), 8.0f);
        draw->AddRect(ImVec2(bc.x - bubHalfW, bc.y - bubHalfH), ImVec2(bc.x + bubHalfW, bc.y + bubHalfH),
            IM_COL32(128, 244, 255, (int)(250.0f * op)), 8.0f, 0, std::max(1.8f, thickness / radiusScale));
        String bubText = strf("[ {} ]", m_hotbarSlot + 1);
        ImVec2 btSize = ImGui::CalcTextSize(bubText.utf8Ptr());
        labels.push_back({ImVec2(bc.x - btSize.x * 0.5f, bc.y - btSize.y * 0.5f), std::move(bubText)});
      }
    }

    for (auto const& label : labels)
      drawLabelWithOutline(draw, label.pos, label.text.utf8Ptr(), labelColor, labelOutline);

    // Enhanced high-contrast reticle (also shown briefly whenever cursor auto-snaps near player)
    int64_t drawNowMs = Time::monotonicMilliseconds();
    bool snapHighlight = drawNowMs < m_cursorSnapHighlightUntilMs;
    if (m_gameplayActive && !m_interfaceObstructed && m_hasCursorInputPosition && (m_config.enhancedAimReticle || snapHighlight)) {
      Vec2F cursorScreen = toScreenSpace(m_cursorInputPosition);
      ImVec2 cp = ip(cursorScreen);
      bool rightDown = m_mouseHoldCounts.value(MouseButton::Right, 0) > 0;
      bool leftDown = m_mouseHoldCounts.value(MouseButton::Left, 0) > 0;
      bool shiftDown = m_keyHoldCounts.value(Key::LShift, 0) > 0;

      ImU32 reticleColor = snapHighlight ? IM_COL32(110, 246, 255, 250)
          : (rightDown ? IM_COL32(255, 185, 64, 240)
          : (shiftDown ? IM_COL32(80, 235, 255, 240)
          : (leftDown ? IM_COL32(255, 240, 120, 245) : IM_COL32(255, 255, 255, 225))));
      ImU32 darkOutline = IM_COL32(12, 14, 18, 210);

      float uiScale = std::max(0.75f, (radius / 56.0f) / radiusScale);
      float gap = 4.0f * uiScale;
      float arm = 10.5f * uiScale;
      float lineT = std::max(1.6f, 2.0f * uiScale);
      float outT = lineT + 2.0f;

      auto drawArm = [&](ImVec2 a, ImVec2 b) {
        draw->AddLine(a, b, darkOutline, outT);
        draw->AddLine(a, b, reticleColor, lineT);
      };
      drawArm(ImVec2(cp.x - arm, cp.y), ImVec2(cp.x - gap, cp.y));
      drawArm(ImVec2(cp.x + gap, cp.y), ImVec2(cp.x + arm, cp.y));
      drawArm(ImVec2(cp.x, cp.y - arm), ImVec2(cp.x, cp.y - gap));
      drawArm(ImVec2(cp.x, cp.y + gap), ImVec2(cp.x, cp.y + arm));

      if (snapHighlight) {
        float t = std::clamp((float)(m_cursorSnapHighlightUntilMs - drawNowMs) / 650.0f, 0.0f, 1.0f);
        float ringR = (gap + 9.0f * uiScale) + 12.0f * uiScale * t;
        draw->AddCircle(cp, ringR, IM_COL32(110, 246, 255, (int)(235.0f * t)), 28, std::max(2.0f, 2.4f * uiScale));
      } else if (leftDown || rightDown) {
        draw->AddCircle(cp, gap + 4.5f * uiScale, reticleColor, 24, std::max(1.4f, 1.6f * uiScale));
      } else if (shiftDown) {
        draw->AddRect(ImVec2(cp.x - gap * 1.4f, cp.y - gap * 1.4f),
                      ImVec2(cp.x + gap * 1.4f, cp.y + gap * 1.4f), reticleColor, 0.0f, 0, std::max(1.4f, 1.5f * uiScale));
      }
    }

    if (m_gameplayActive && !m_interfaceObstructed && m_config.revamped && m_combatState.inWorld) {
      float uiScale = std::max(0.75f, (radius / 56.0f) / radiusScale);
      auto drawBrackets = [&](ImVec2 c, float boxHalf, float arm, ImU32 color) {
        ImU32 dark = IM_COL32(10, 14, 20, (int)(205.0f * op));
        float w = std::max(2.0f, 2.5f * uiScale);
        auto corner = [&](ImVec2 p, ImVec2 dx, ImVec2 dy) {
          draw->AddLine(ImVec2(p.x + dx.x, p.y + dx.y), p, dark, w + 2.0f);
          draw->AddLine(p, ImVec2(p.x + dy.x, p.y + dy.y), dark, w + 2.0f);
          draw->AddLine(ImVec2(p.x + dx.x, p.y + dx.y), p, color, w);
          draw->AddLine(p, ImVec2(p.x + dy.x, p.y + dy.y), color, w);
        };
        corner(ImVec2(c.x - boxHalf, c.y - boxHalf), ImVec2(arm, 0), ImVec2(0, arm));
        corner(ImVec2(c.x + boxHalf, c.y - boxHalf), ImVec2(-arm, 0), ImVec2(0, arm));
        corner(ImVec2(c.x - boxHalf, c.y + boxHalf), ImVec2(arm, 0), ImVec2(0, -arm));
        corner(ImVec2(c.x + boxHalf, c.y + boxHalf), ImVec2(-arm, 0), ImVec2(0, -arm));
      };

      if (m_config.tapToInteract && !m_combatState.buildingItemEquipped
          && m_config.directTouchSingleAction.kind == MobileTouchActionKind::None
          && m_config.directTouchGestureMode == DirectTouchGestureMode::Touchpad
          && m_combatState.hasInteractTarget) {
        Vec2F is = toScreenSpace(m_combatState.interactScreenPos);
        drawBrackets(ip(is), 18.0f * uiScale, 8.0f * uiScale, IM_COL32(96, 238, 255, (int)(225.0f * op)));
      }
      if ((m_autoAimActive || m_combatState.manualTargetLocked)
          && m_combatState.combatItemEquipped && !m_combatState.manualAimBlocked && m_combatState.hasLockTarget) {
        Vec2F ts = toScreenSpace(m_combatState.targetScreenPos);
        drawBrackets(ip(ts), 22.0f * uiScale, 10.0f * uiScale, IM_COL32(255, 96, 80, (int)(240.0f * op)));
      }
    }
  }

  bool overlayEnabled() const {
    return m_config.enabled && m_gameplayActive;
  }

private:
  bool elementVisible(MobileTouchElement const& element) const {
    if (!element.enabled)
      return false;
    if (!m_config.revamped)
      return true;
    if (m_interfaceObstructed && element.hideWhenWindowsOpen)
      return false;
    if (m_overlayVisibility == 0 || element.action.kind == MobileTouchActionKind::OverlayVisibilityCycle || element.id == "pause")
      return true;
    return m_overlayVisibility == 1 && (element.kind == MobileTouchElementKind::Joystick || element.kind == MobileTouchElementKind::AimJoystick);
  }

  void updateAimAttack() {
    float mag = m_aimVec.magnitude();
    float threshold = std::clamp(m_config.aimStickAutoFireThreshold, 0.0f, 1.0f);
    bool active = m_config.revamped && m_aimJoystickActive && mag > 0.0001f
        && threshold < 0.999f && mag >= threshold;
    bool autoRightFallback = (m_touchAimMode == 0 && !m_combatState.primaryWeapon && m_combatState.altWeapon);
    bool wantLeft = active && ((m_touchAimMode == 0 && !autoRightFallback) || m_touchAimMode == 2);
    bool wantRight = active && (m_touchAimMode == 1 || m_touchAimMode == 2 || autoRightFallback);
    if ((wantLeft || wantRight) && m_combatState.semiAutoWeaponEquipped && !m_combatState.chargeWeaponEquipped) {
      int64_t now = Time::monotonicMilliseconds();
      if (m_aimSemiCycleStartMs == 0)
        m_aimSemiCycleStartMs = now;
      bool pulse = ((now - m_aimSemiCycleStartMs) % 240) < 140;
      wantLeft = wantLeft && pulse;
      wantRight = wantRight && pulse;
    } else {
      m_aimSemiCycleStartMs = 0;
    }
    setMouseOwner("touchAimLeft", MouseButton::Left, wantLeft);
    setMouseOwner("touchAimRight", MouseButton::Right, wantRight);
  }

  enum class FingerRole {
    None,
    UiPointer,
    Joystick,
    AimJoystick,
    Aim,
    SuppressedTap,
    SecondaryHold,
    ActionButton,
    DPad,
    HotbarSlider
  };

  struct FingerState {
    FingerRole role = FingerRole::None;
    Vec2F startPos;
    Vec2F currentPos;
    String elementId;
    MobileTouchAction action;
    MobileTouchPressMode pressMode = MobileTouchPressMode::Hold;
    int64_t downTimeMs = 0;
    bool movedTooFarForTap = false;
    // Touchpad mode (FingerRole::Aim) and dragToAim ActionButtons: raw finger
    // anchor & timestamp as of the last update, used to compute swipe delta
    // and speed-dependent acceleration.
    Vec2F touchpadAnchor;
    int64_t lastMotionMs = 0;
    bool dragAimEnabled = false;
    bool dragAimEngaged = false;
    int hotbarSlot = -1;
    bool uiDragEngaged = false;
    bool uiScrollCandidate = false;
    bool uiScrolling = false;
    float uiScrollAccumY = 0.0f;
    bool wheelMoved = false;
    Vec2F wheelAnchor;
    bool directBuildPaint = false;
    bool previewBuildAim = false;
  };

  void hotbarSliderRect(MobileTouchElement const& element, Vec2F& outMin, Vec2F& outMax) const {
    Vec2F center = elementCenter(element);
    float radius = controlRadius();
    float elemScale = std::clamp(element.size, 0.45f, 2.4f);
    Vec2F canvas = canvasSize();
    float maxLen = element.vertical ? canvas[1] * 0.36f : canvas[0] * 0.30f;
    float halfLen = std::clamp(radius * elemScale * 2.55f, radius * 0.9f, std::max(radius * 0.9f, maxLen));
    float halfThick = radius * elemScale * 0.42f;
    if (element.vertical) {
      outMin = {center[0] - halfThick, center[1] - halfLen};
      outMax = {center[0] + halfThick, center[1] + halfLen};
    } else {
      outMin = {center[0] - halfLen, center[1] - halfThick};
      outMax = {center[0] + halfLen, center[1] + halfThick};
    }
  }

  static int hotbarSliderSlotAt(Vec2F const& pos, Vec2F const& rMin, Vec2F const& rMax, bool vertical) {
    float span = std::max(1.0f, vertical ? (rMax[1] - rMin[1]) : (rMax[0] - rMin[0]));
    float coord = vertical ? (pos[1] - rMin[1]) : (pos[0] - rMin[0]);
    float t = std::clamp(coord / span, 0.0f, 0.9999f);
    return std::clamp((int)std::floor(t * 6.0f), 0, 5);
  }

  void selectHotbarSlot(int slot, String const& elementId) {
    static constexpr Key hotbarKeys[6] = {Key::One, Key::Two, Key::Three, Key::Four, Key::Five, Key::Six};
    slot = std::clamp(slot, 0, 5);
    if (m_hotbarSlot != slot)
      pulseHaptic(20, 195, 18);
    m_hotbarSlot = slot;
    startPulsedAction(keyAction(hotbarKeys[slot]), strf("{}:slot{}", elementId, slot));
  }

  static bool insideCircle(Vec2F const& p, Vec2F const& center, float radius) {
    return (p - center).magnitudeSquared() <= radius * radius;
  }

  Vec2F canvasSize() const {
    Vec2U const& ws = *m_windowSize;
    float w = (float)ws[0];
    float h = (float)ws[1];
    if (m_safeAreaPtr) {
      if (ws[0] > m_safeAreaPtr->left + m_safeAreaPtr->right)
        w = (float)(ws[0] - m_safeAreaPtr->left - m_safeAreaPtr->right);
      if (ws[1] > m_safeAreaPtr->top + m_safeAreaPtr->bottom)
        h = (float)(ws[1] - m_safeAreaPtr->top - m_safeAreaPtr->bottom);
    }
    return {w, h};
  }

  Vec2F elementCenter(MobileTouchElement const& element) const {
    Vec2F s = canvasSize();
    return {
      std::clamp(element.position[0], 0.02f, 0.98f) * s[0],
      std::clamp(element.position[1], 0.02f, 0.98f) * s[1]
    };
  }

  MobileTouchElement const* findElement(String const& id) const {
    for (auto const& element : m_elements) {
      if (element.id == id)
        return &element;
    }
    return nullptr;
  }

  bool heldElement(String const& id) const {
    return m_heldElements.contains(id) || m_toggledElements.contains(id) || m_dpadHeld.contains(id + ":up") || m_dpadHeld.contains(id + ":down")
        || m_dpadHeld.contains(id + ":left") || m_dpadHeld.contains(id + ":right");
  }

  // ImGui draw lists use SDL window coordinates (logical points on iOS, physical
  // pixels on Android).  Derive the physical-pixel-to-ImGui-unit ratio from the
  // full SDL window size so the scale is always the true device pixel ratio,
  // independent of any safe-area inset.  Safe-area offsets are applied separately
  // in drawOverlay() so buttons land at the correct physical position.
  Vec2F physicalToDrawScale() const {
    Vec2U const& ws = *m_windowSize;

    if (ImGui::GetCurrentContext()) {
      ImVec2 displaySize = ImGui::GetIO().DisplaySize;
      if (displaySize.x > 0.0f && displaySize.y > 0.0f)
        return {
          std::max(1.0f, (float)ws[0] / displaySize.x),
          std::max(1.0f, (float)ws[1] / displaySize.y)
        };
    }

#ifdef STAR_SYSTEM_IOS
    if (m_displayScalePtr)
      return Vec2F::filled(std::max(1.0f, std::round(*m_displayScalePtr)));
#endif

    return Vec2F::filled(1.0f);
  }

  float controlRadius() const {
    Vec2F drawScale = physicalToDrawScale();
    float radiusScale = std::max(1.0f, std::min(drawScale[0], drawScale[1]));
    Vec2F drawSize = {
      (float)(*m_windowSize)[0] / drawScale[0],
      (float)(*m_windowSize)[1] / drawScale[1]
    };
    float shortSide = std::min(drawSize[0], drawSize[1]);
    float scale = shortSide / 720.0f;
    if (m_config.tabletMode) {
      float raw = 56.0f * radiusScale * m_config.size * scale;
      if (m_displayScalePtr && *m_displayScalePtr > 0.0f) {
        float cap = 48.0f * (*m_displayScalePtr) * m_config.size;
        float floorVal = shortSide * 0.048f * m_config.size;
        return std::clamp(raw, std::min(floorVal, cap), cap);
      }
      return 56.0f * radiusScale * m_config.size * std::min(scale, 1.35f);
    }
    // The sprite layout scales down with a smaller viewport too; the legacy
    // layout retains its original minimum size.
    return 56.0f * radiusScale * m_config.size * (m_config.revamped ? scale : std::max(1.0f, scale));
  }

  float touchCursorOffsetPixels() const {
    if (m_config.touchCursorOffsetY <= 0.0f)
      return 0.0f;
    float dpScale = (m_displayScalePtr && *m_displayScalePtr > 0.0f)
        ? *m_displayScalePtr
        : std::max(1.0f, controlRadius() / 56.0f);
    return std::clamp(m_config.touchCursorOffsetY, 0.0f, 140.0f) * dpScale;
  }

  Vec2F applyDirectTouchOffset(Vec2F const& rawPos) const {
    float offset = touchCursorOffsetPixels();
    Vec2F canvas = canvasSize();
    return {
      std::clamp(rawPos[0], 0.0f, canvas[0]),
      std::clamp(rawPos[1] - offset, 0.0f, canvas[1])
    };
  }

  Vec2F scaleTouchpadDelta(Vec2F const& rawDelta, int64_t dtMs) const {
    float sens = std::clamp(m_config.touchpadSensitivity, 0.25f, 4.0f);
    float accel = m_combatState.buildingItemEquipped ? 0.0f : std::clamp(m_config.touchpadAcceleration, 0.0f, 3.0f);
    if (accel <= 0.001f)
      return rawDelta * sens;
    float dtSec = std::clamp((float)std::max<int64_t>(dtMs, 4) / 1000.0f, 0.004f, 0.1f);
    float refPx = std::max(24.0f, controlRadius());
    float speed = (rawDelta.magnitude() / refPx) / dtSec;
    float t = std::clamp((speed - 1.5f) / 10.5f, 0.0f, 1.0f);
    float lowDamp = 1.0f + (0.65f - 1.0f) * std::min(1.0f, accel);
    float gain = lowDamp + (1.0f + accel - lowDamp) * (t * t);
    return rawDelta * (sens * gain);
  }

  void moveRelativeCursor(Vec2F const& rawDelta, int64_t dtMs) {
    Vec2F delta = scaleTouchpadDelta(rawDelta, dtMs);
    if (m_combatState.buildingItemEquipped)
      delta *= 0.75f;
    Vec2F canvas = canvasSize();
    Vec2F cursorPos = m_hasCursorInputPosition ? toScreenSpace(m_cursorInputPosition) : canvas * 0.5f;
    cursorPos = {
      std::clamp(cursorPos[0] + delta[0], 0.0f, canvas[0]),
      std::clamp(cursorPos[1] + delta[1], 0.0f, canvas[1])
    };
    if (m_primaryHeld && m_config.directTouchGestureMode == DirectTouchGestureMode::Touchpad)
      m_primaryTouchPos = cursorPos;
    emitMouseMove(cursorPos);
  }

  float tapMovementThreshold() const {
    return controlRadius() * 0.35f;
  }

  bool isTap(FingerState const& state, Vec2F const& releasePos) const {
    if (state.movedTooFarForTap)
      return false;
    if (Time::monotonicMilliseconds() - state.downTimeMs > 220)
      return false;
    return (releasePos - state.startPos).magnitude() <= tapMovementThreshold();
  }

  void trackTapMotion(FingerState& state, Vec2F const& pos) {
    state.currentPos = pos;
    if (!state.movedTooFarForTap && (pos - state.startPos).magnitude() > tapMovementThreshold())
      state.movedTooFarForTap = true;
  }

  Vec2F toScreen(float x, float y) const {
    // SDL finger events can be normalized [0..1] or already in render-space
    // depending on conversion/platform path.
    Vec2F pos;
    if (x >= 0.0f && x <= 1.0f && y >= 0.0f && y <= 1.0f) {
      pos = {
        x * (float)(*m_windowSize)[0],
        y * (float)(*m_windowSize)[1]
      };
    } else if (ImGui::GetCurrentContext()) {
      ImVec2 displaySize = ImGui::GetIO().DisplaySize;
      Vec2F drawScale = physicalToDrawScale();
      if (displaySize.x > 0.0f && displaySize.y > 0.0f && (drawScale[0] > 1.0f || drawScale[1] > 1.0f)
          && x >= 0.0f && x <= displaySize.x && y >= 0.0f && y <= displaySize.y) {
        pos = { x * drawScale[0], y * drawScale[1] };
      } else {
        pos = { x, y };
      }
    } else {
      pos = { x, y };
    }

    // Translate from full-screen physical coords to game-canvas coords by
    // subtracting the safe-area insets (top-left origin offset).
    if (m_safeAreaPtr) {
      pos[0] -= (float)m_safeAreaPtr->left;
      pos[1] -= (float)m_safeAreaPtr->top;
    }
    return pos;
  }

  Vec2F toInputSpace(Vec2F const& pos) const {
    Vec2F physicalCanvas = canvasSize();
    Vec2F renderCanvas = m_renderCanvasSize ? Vec2F(*m_renderCanvasSize) : physicalCanvas;
    Vec2F scaled{
      physicalCanvas[0] > 0.0f ? pos[0] * renderCanvas[0] / physicalCanvas[0] : pos[0],
      physicalCanvas[1] > 0.0f ? pos[1] * renderCanvas[1] / physicalCanvas[1] : pos[1]
    };

    // Y-flip: game input space has y=0 at bottom; screen space has y=0 at top.
    // Use render-canvas height to match the renderer's logical resolution.
    return {scaled[0], renderCanvas[1] - scaled[1]};
  }

  Vec2F toScreenSpace(Vec2F const& pos) const {
    Vec2F physicalCanvas = canvasSize();
    Vec2F renderCanvas = m_renderCanvasSize ? Vec2F(*m_renderCanvasSize) : physicalCanvas;
    return {
      renderCanvas[0] > 0.0f ? pos[0] * physicalCanvas[0] / renderCanvas[0] : pos[0],
      renderCanvas[1] > 0.0f ? (renderCanvas[1] - pos[1]) * physicalCanvas[1] / renderCanvas[1] : pos[1]
    };
  }

  Vec2F inputCanvasSize() const {
    return m_renderCanvasSize ? Vec2F(*m_renderCanvasSize) : canvasSize();
  }

  void assignFinger(uint64_t finger, Vec2F const& pos) {
    if (auto old = m_fingers.ptr(finger)) {
      Vec2F oldPos = old->currentPos;
      releaseFinger(finger, oldPos, true);
    }

    m_lastPointerInput = toInputSpace(pos);
    float radius = controlRadius();

    FingerState state;
    state.startPos = pos;
    state.currentPos = pos;
    state.downTimeMs = Time::monotonicMilliseconds();

    bool claimedControl = false;
    for (unsigned pass = 0; m_gameplayActive && pass < (m_config.revamped ? 2u : 1u) && !claimedControl; ++pass) {
      for (auto const& element : m_elements) {
        if (m_config.revamped && ((element.kind == MobileTouchElementKind::Button || element.kind == MobileTouchElementKind::HotbarSlider) != (pass == 0)))
          continue;
        if (!elementVisible(element))
          continue;
        if (element.kind == MobileTouchElementKind::PerformanceCounter
            || element.kind == MobileTouchElementKind::TargetWheel)
          continue;

        if (element.kind == MobileTouchElementKind::HotbarSlider) {
          Vec2F rMin, rMax;
          hotbarSliderRect(element, rMin, rMax);
          float pad = 8.0f;
          if (pos[0] >= rMin[0] - pad && pos[0] <= rMax[0] + pad
              && pos[1] >= rMin[1] - pad && pos[1] <= rMax[1] + pad) {
            int slot = hotbarSliderSlotAt(pos, rMin, rMax, element.vertical);
            state.role = FingerRole::HotbarSlider;
            state.elementId = element.id;
            state.hotbarSlot = slot;
            m_hotbarSliderElementId = element.id;
            selectHotbarSlot(slot, element.id);
            claimedControl = true;
            break;
          }
          continue;
        }

        Vec2F center = elementCenter(element);
        float elementRadius = radius * std::clamp(element.size, 0.45f, 2.4f);
        Vec2F buttonDelta = pos - center;
        bool buttonHit = m_config.revamped
            ? std::abs(buttonDelta[0]) <= elementRadius * 0.66f && std::abs(buttonDelta[1]) <= elementRadius * 0.66f
            : insideCircle(pos, center, elementRadius * 0.70f);
        if (element.kind == MobileTouchElementKind::Button && buttonHit) {
          state.role = FingerRole::ActionButton;
          state.elementId = element.id;
          state.action = element.action;
          state.pressMode = element.pressMode;
          state.dragAimEnabled = element.dragToAim;
          state.dragAimEngaged = false;
          state.wheelMoved = false;
          state.wheelAnchor = element.position;
          state.touchpadAnchor = pos;
          state.lastMotionMs = state.downTimeMs;
          if (element.dragToAim && !m_hasCursorInputPosition) {
            ensureAimTarget();
            syncVirtualAimCursor(true, true);
          }
          if (element.action.kind != MobileTouchActionKind::OverlayVisibilityCycle)
            m_fingers[finger] = state;
          pressActionButton(element);
          claimedControl = true;
          break;
        } else if (element.kind == MobileTouchElementKind::DPad && insideCircle(pos, center, elementRadius * 1.15f)) {
          state.role = FingerRole::DPad;
          state.elementId = element.id;
          updateDPadFinger(state, pos);
          claimedControl = true;
          break;
        } else if (element.kind == MobileTouchElementKind::Joystick && insideCircle(pos, center, elementRadius * (m_config.floatingJoysticks ? 1.35f : 1.25f)) && !m_joystickActive) {
          state.role = FingerRole::Joystick;
          state.elementId = element.id;
          m_joystickActive = true;
          m_joystickFinger = finger;
          m_joystickElementId = element.id;
          m_joystickOrigin = m_config.floatingJoysticks ? pos : center;
          m_joystickCurrent = pos;
          m_moveVec = {};
          claimedControl = true;
          break;
        } else if (element.kind == MobileTouchElementKind::AimJoystick && insideCircle(pos, center, elementRadius * (m_config.floatingJoysticks ? 1.35f : 1.25f)) && !m_aimJoystickActive) {
          state.role = FingerRole::AimJoystick;
          state.elementId = element.id;
          m_aimJoystickActive = true;
          m_aimJoystickFinger = finger;
          m_aimJoystickElementId = element.id;
          m_aimJoystickOrigin = m_config.floatingJoysticks ? pos : center;
          m_aimJoystickCurrent = pos;
          m_lastAimFrameMs = state.downTimeMs;
          ensureAimTarget();
          if (m_config.floatingJoysticks) {
            m_aimVec = {};
            updateAimAttack();
          } else {
            updateAimJoystickFinger(state, pos);
          }
          claimedControl = true;
          break;
        }
      }
    }

    bool uiHit = !m_gameplayActive || (m_interfaceObstructed && m_config.revamped);
    if (!claimedControl && !uiHit && m_hudHitTest && m_gameplayActive)
      uiHit = m_hudHitTest(toInputSpace(pos));

    if (claimedControl) {
      // already assigned above
    } else if (uiHit) {
      // Title/character menus and tapped HUD panels/buttons use absolute pointer input,
      // independent of gameplay layout, gesture bindings and the overlay preference.
      state.role = FingerRole::UiPointer;
      emitMouseMove(pos);
      if (m_gameplayActive && m_uiScrollHitTest && m_uiScrollHitTest(toInputSpace(pos))) {
        state.uiScrollCandidate = true;
        state.touchpadAnchor = pos;
      } else {
        setMouseOwner(strf("uiTouch{}", finger), MouseButton::Left, true);
      }
    } else if (!m_config.directTouchGestures) {
      state.role = FingerRole::None;
      state.movedTooFarForTap = true;
    } else if (m_joystickActive && insideCircle(pos, m_joystickOrigin, radius * 1.35f)) {
      // Prevent accidental aiming while thumb rides around the virtual joystick.
      // Quick taps in this region still become UI clicks on release.
      state.role = FingerRole::SuppressedTap;
    } else if (m_config.touchpadRightZoneOnly
        && !(m_combatState.buildingItemEquipped && m_gameplayActive && !m_interfaceObstructed)
        && !m_primaryHeld && pos[0] < canvasSize()[0] * 0.38f) {
      // Right-zone isolation: quick taps on the left side still click HUD/hotbar,
      // while accidental drags near the movement thumb never hijack aiming.
      state.role = FingerRole::SuppressedTap;
    } else if (m_primaryHeld && m_aimFinger != finger && !m_secondaryHeld) {
      state.role = FingerRole::SecondaryHold;
      m_secondaryHeld = true;
      m_secondaryFinger = finger;
      m_secondaryTouchPos = m_primaryHeld ? m_primaryTouchPos : pos;

      // Let the two-finger gesture's action take precedence while held.
      if (m_primaryMouseHeld) {
        releaseDirectGestureAction(m_config.directTouchSingleAction, DirectTouchSingleOwner);
        m_primaryMouseHeld = false;
        m_primaryPausedForSecondary = true;
      }

      m_secondaryMouseHeld = true;
      emitMouseMove(m_secondaryTouchPos);
      pressDirectGestureAction(m_config.directTouchTwoFingerAction, DirectTouchTwoFingerOwner);
    } else if (m_primaryHeld) {
      // A third touch should not steal ownership of the primary attack/aim
      // button or synthesize a click while the primary button is still held.
      state.role = FingerRole::SuppressedTap;
      state.movedTooFarForTap = true;
    } else {
      state.role = FingerRole::Aim;
      m_aimFinger = finger;
      m_primaryHeld = true;
      m_primaryFingerRawPos = pos;
      state.lastMotionMs = state.downTimeMs;
      if (m_combatState.buildingItemEquipped && m_gameplayActive && !m_interfaceObstructed) {
        if (!m_config.previewBeforeBuild) {
          state.directBuildPaint = true;
          m_primaryMouseHeld = false;
          m_primaryTouchPos = pos;
          m_manualAimUntilMs = state.downTimeMs + 900;
          pulseHaptic(18, 175, 25);
          emitMouseMove(m_primaryTouchPos);
          setMouseOwner("directBuildPaint",
              m_combatState.buildPlaceBackground ? MouseButton::Right : MouseButton::Left, true);
        } else {
          state.previewBuildAim = true;
          m_primaryMouseHeld = false;
          m_manualAimUntilMs = state.downTimeMs + 900;
          if (m_config.directTouchGestureMode == DirectTouchGestureMode::Touchpad) {
            Vec2F cursorPos = m_hasCursorInputPosition ? toScreenSpace(m_cursorInputPosition) : canvasSize() * 0.5f;
            state.touchpadAnchor = pos;
            m_primaryTouchPos = cursorPos;
            emitMouseMove(cursorPos);
          } else {
            m_primaryTouchPos = pos;
            emitMouseMove(m_primaryTouchPos);
          }
        }
      } else {
        m_primaryMouseHeld = true;
        // Cursor tracking always happens regardless of what action is
        // configured below: moving your finger while touching aims the
        // reticle, independent of what fires on press.
        if (m_config.directTouchGestureMode == DirectTouchGestureMode::Touchpad) {
          // Touchpad mode: the cursor stays put on finger-down and only moves
          // by the swipe delta from here (see updateFinger), instead of
          // warping to the finger's position like touchscreen mode does.
          Vec2F cursorPos = m_hasCursorInputPosition ? toScreenSpace(m_cursorInputPosition) : canvasSize() * 0.5f;
          state.touchpadAnchor = pos;
          m_primaryTouchPos = cursorPos;
          emitMouseMove(cursorPos);
        } else {
          m_primaryTouchPos = applyDirectTouchOffset(pos);
          emitMouseMove(m_primaryTouchPos);
        }
        pressDirectGestureAction(m_config.directTouchSingleAction, DirectTouchSingleOwner);
      }
    }

    if (!(claimedControl && state.role == FingerRole::ActionButton && state.action.kind != MobileTouchActionKind::OverlayVisibilityCycle))
      m_fingers[finger] = state;
    if (m_config.revamped && !m_config.floatingJoysticks && state.role == FingerRole::Joystick)
      updateFinger(finger, pos);
  }

  void updateFinger(uint64_t finger, Vec2F const& pos) {
    auto ptr = m_fingers.ptr(finger);
    if (!ptr)
      return;

    m_lastPointerInput = toInputSpace(pos);
    trackTapMotion(*ptr, pos);

    if (ptr->role == FingerRole::UiPointer) {
      float dragThreshold = std::max(12.0f, controlRadius() * 0.14f);
      if (ptr->uiScrollCandidate) {
        if (!ptr->uiScrolling && (pos - ptr->startPos).magnitude() >= dragThreshold) {
          ptr->uiScrolling = true;
          ptr->uiScrollAccumY = 0.0f;
          ptr->touchpadAnchor = pos;
        }
        if (ptr->uiScrolling) {
          float dy = pos[1] - ptr->touchpadAnchor[1];
          ptr->touchpadAnchor = pos;
          ptr->uiScrollAccumY += dy;
          float step = std::max(18.0f, controlRadius() * 0.22f);
          Vec2F wheelPos = toInputSpace(ptr->startPos);
          while (ptr->uiScrollAccumY <= -step) {
            emitEvent(MouseWheelEvent{MouseWheel::Down, wheelPos});
            ptr->uiScrollAccumY += step;
          }
          while (ptr->uiScrollAccumY >= step) {
            emitEvent(MouseWheelEvent{MouseWheel::Up, wheelPos});
            ptr->uiScrollAccumY -= step;
          }
        }
      } else {
        if (!ptr->uiDragEngaged && (pos - ptr->startPos).magnitude() >= dragThreshold)
          ptr->uiDragEngaged = true;
        if (ptr->uiDragEngaged)
          emitMouseMove(pos);
      }
    } else if (ptr->role == FingerRole::HotbarSlider) {
      if (auto element = findElement(ptr->elementId)) {
        Vec2F rMin, rMax;
        hotbarSliderRect(*element, rMin, rMax);
        int slot = hotbarSliderSlotAt(pos, rMin, rMax, element->vertical);
        if (slot != ptr->hotbarSlot) {
          ptr->hotbarSlot = slot;
          selectHotbarSlot(slot, ptr->elementId);
        }
      }
    } else if (ptr->role == FingerRole::Joystick) {
      m_joystickCurrent = pos;
      float radius = controlRadius();
      if (auto element = findElement(ptr->elementId))
        radius *= std::clamp(element->size, 0.45f, 2.4f);
      Vec2F delta = pos - m_joystickOrigin;
      float mag = delta.magnitude();
      if (mag > radius)
        delta = delta / mag * radius;

      if (m_config.revamped)
        m_joystickCurrent = m_joystickOrigin + delta;
      float normMag = delta.magnitude() / radius;
      if (normMag < m_config.deadzone)
        m_moveVec = {};
      else
        m_moveVec = delta / radius;
    } else if (ptr->role == FingerRole::AimJoystick) {
      updateAimJoystickFinger(*ptr, pos);
      if (m_aimVec.magnitudeSquared() > 0.0001f)
        m_manualAimUntilMs = Time::monotonicMilliseconds() + 900;
    } else if (ptr->role == FingerRole::ActionButton) {
      if (isWheelAction(ptr->action)) {
        Vec2F delta = pos - ptr->startPos;
        float radius = std::clamp(controlRadius() * 1.15f, 44.0f, 88.0f);
        Vec2F dir{delta[0] / radius, -delta[1] / radius};
        if (delta.magnitude() >= 18.0f)
          ptr->wheelMoved = true;
        if (ptr->action.kind == MobileTouchActionKind::ManipulatorWheel) {
          if (m_manipulatorWheelHandler)
            m_manipulatorWheelHandler(false, false, false, dir, ptr->wheelAnchor);
        } else {
          emitEvent(ActionWheelEvent{false, false, false, dir, actionWheelTypeFor(ptr->action)});
        }
      } else if (ptr->dragAimEnabled) {
        int64_t now = Time::monotonicMilliseconds();
        bool isFreelook = ptr->elementId == "freelook"
            || (ptr->action.kind == MobileTouchActionKind::Key && ptr->action.key == Key::LCtrl);
        if (!ptr->dragAimEngaged) {
          if ((pos - ptr->startPos).magnitude() >= controlRadius() * 0.12f) {
            ptr->dragAimEngaged = true;
            ptr->touchpadAnchor = pos;
            ptr->lastMotionMs = now;
            if (isFreelook)
              m_manualAimUntilMs = now + 900;
          }
        } else {
          Vec2F delta = pos - ptr->touchpadAnchor;
          int64_t dtMs = now - ptr->lastMotionMs;
          ptr->touchpadAnchor = pos;
          ptr->lastMotionMs = now;
          if (isFreelook) {
            delta *= 1.75f;
            m_manualAimUntilMs = now + 900;
          } else if (delta.magnitudeSquared() > 4.0f) {
            m_manualAimUntilMs = now + 900;
          }
          moveRelativeCursor(delta, dtMs);
        }
      }
    } else if (ptr->role == FingerRole::Aim) {
      m_primaryFingerRawPos = pos;
      if (ptr->directBuildPaint) {
        m_primaryTouchPos = pos;
        emitMouseMove(m_primaryTouchPos);
        m_manualAimUntilMs = Time::monotonicMilliseconds() + 900;
      } else if (ptr->previewBuildAim) {
        int64_t now = Time::monotonicMilliseconds();
        if (m_config.directTouchGestureMode == DirectTouchGestureMode::Touchpad) {
          Vec2F delta = pos - ptr->touchpadAnchor;
          int64_t dtMs = now - ptr->lastMotionMs;
          ptr->touchpadAnchor = pos;
          ptr->lastMotionMs = now;
          if (delta.magnitudeSquared() > 4.0f)
            m_manualAimUntilMs = now + 900;
          moveRelativeCursor(delta, dtMs);
        } else {
          m_primaryTouchPos = pos;
          emitMouseMove(m_primaryTouchPos);
          m_manualAimUntilMs = now + 900;
        }
      } else if (m_config.directTouchGestureMode == DirectTouchGestureMode::Touchpad) {
        int64_t now = Time::monotonicMilliseconds();
        Vec2F delta = pos - ptr->touchpadAnchor;
        int64_t dtMs = now - ptr->lastMotionMs;
        ptr->touchpadAnchor = pos;
        ptr->lastMotionMs = now;
        if (delta.magnitudeSquared() > 4.0f)
          m_manualAimUntilMs = now + 900;
        moveRelativeCursor(delta, dtMs);
      } else {
        if ((pos - ptr->startPos).magnitudeSquared() > 9.0f)
          m_manualAimUntilMs = Time::monotonicMilliseconds() + 900;
        m_primaryTouchPos = applyDirectTouchOffset(pos);
        emitMouseMove(m_primaryTouchPos);
      }
    } else if (ptr->role == FingerRole::SecondaryHold && m_secondaryMouseHeld) {
      m_secondaryTouchPos = m_primaryHeld ? m_primaryTouchPos : pos;
      emitMouseMove(m_secondaryTouchPos);
    } else if (ptr->role == FingerRole::DPad) {
      updateDPadFinger(*ptr, pos);
    }
  }

  void releaseFinger(uint64_t finger, Vec2F const& pos, bool canceled = false) {
    auto ptr = m_fingers.ptr(finger);
    if (!ptr)
      return;

    bool tap = !canceled && isTap(*ptr, pos);

    switch (ptr->role) {
      case FingerRole::UiPointer:
        if (ptr->uiScrollCandidate) {
          if (!ptr->uiScrolling && !canceled) {
            emitMouseMove(ptr->startPos);
            emitMouseClick(ptr->startPos, MouseButton::Left);
          }
        } else {
          emitMouseMove(ptr->uiDragEngaged ? pos : ptr->startPos);
          setMouseOwner(strf("uiTouch{}", finger), MouseButton::Left, false);
        }
        break;
      case FingerRole::HotbarSlider:
        if (m_hotbarSliderElementId == ptr->elementId)
          m_hotbarSliderElementId.clear();
        break;
      case FingerRole::Joystick:
        if (!m_config.revamped && tap && m_moveVec.magnitudeSquared() <= m_config.deadzone * m_config.deadzone)
          emitMouseClick(pos);
        m_joystickActive = false;
        m_joystickElementId.clear();
        m_moveVec = {};
        m_joystickFinger = 0;
        break;
      case FingerRole::AimJoystick:
        m_aimJoystickActive = false;
        m_aimJoystickElementId.clear();
        m_aimJoystickFinger = 0;
        m_aimVec = {};
        m_lastAimFrameMs = 0;
        updateAimAttack();
        break;
      case FingerRole::Aim: {
        bool doInteractTap = !ptr->directBuildPaint && !ptr->previewBuildAim && tap && m_config.tapToInteract && m_interactTapHandler
            && m_config.directTouchSingleAction.kind == MobileTouchActionKind::None
            && !m_primaryPausedForSecondary && !m_interfaceObstructed;
        if (ptr->directBuildPaint) {
          setMouseOwner("directBuildPaint", MouseButton::Left, false);
          setMouseOwner("directBuildPaint", MouseButton::Right, false);
          m_primaryMouseHeld = false;
        } else if (ptr->previewBuildAim) {
          if (tap && !m_primaryPausedForSecondary && m_combatState.buildingItemEquipped && !m_interfaceObstructed) {
            Vec2F placePos = (m_config.directTouchGestureMode == DirectTouchGestureMode::Touchpad)
                ? (m_hasCursorInputPosition ? toScreenSpace(m_cursorInputPosition) : pos)
                : pos;
            pulseHaptic(18, 175, 25);
            emitMouseMove(placePos);
            emitMouseClick(placePos, m_combatState.buildPlaceBackground ? MouseButton::Right : MouseButton::Left);
          }
          m_primaryMouseHeld = false;
        } else if (m_primaryMouseHeld) {
          // The cursor position was already kept in sync via emitMouseMove
          // during updateFinger, so releasing here reads that tracked
          // position rather than the raw release pos (in touchpad mode they
          // can differ significantly -- cursor position is delta-tracked,
          // not 1:1 with the finger).
          releaseDirectGestureAction(m_config.directTouchSingleAction, DirectTouchSingleOwner);
          m_primaryMouseHeld = false;
        }
        m_primaryHeld = false;
        m_aimFinger = 0;
        if (doInteractTap) {
          Vec2F tapPos = m_config.directTouchGestureMode == DirectTouchGestureMode::Touchscreen
              ? applyDirectTouchOffset(pos)
              : pos;
          if (m_interactTapHandler(toInputSpace(tapPos)))
            emitMouseMove(tapPos);
        }
        break;
      }
      case FingerRole::SuppressedTap:
        if (tap) {
          if (m_combatState.buildingItemEquipped && m_config.previewBeforeBuild && !m_interfaceObstructed) {
            pulseHaptic(18, 175, 25);
            emitMouseMove(pos);
            emitMouseClick(pos, m_combatState.buildPlaceBackground ? MouseButton::Right : MouseButton::Left);
          } else if (m_config.tapToInteract && m_interactTapHandler
              && m_config.directTouchSingleAction.kind == MobileTouchActionKind::None
              && !m_interfaceObstructed) {
            if (m_interactTapHandler(toInputSpace(pos)))
              emitMouseMove(pos);
          } else {
            emitMouseClick(pos);
          }
        }
        break;
      case FingerRole::SecondaryHold:
        if (m_secondaryMouseHeld && m_secondaryFinger == finger) {
          m_secondaryTouchPos = m_primaryHeld ? m_primaryTouchPos : pos;
          emitMouseMove(m_secondaryTouchPos);
          releaseDirectGestureAction(m_config.directTouchTwoFingerAction, DirectTouchTwoFingerOwner);
          m_secondaryMouseHeld = false;
        } else if (tap) {
          Vec2F target = m_primaryHeld ? m_primaryTouchPos : pos;
          emitMouseMove(target);
          emitMouseClick(target, MouseButton::Right);
        }
        m_secondaryHeld = false;
        m_secondaryFinger = 0;

        if (m_primaryPausedForSecondary && m_primaryHeld && !m_primaryMouseHeld) {
          emitMouseMove(m_primaryTouchPos);
          pressDirectGestureAction(m_config.directTouchSingleAction, DirectTouchSingleOwner);
          m_primaryMouseHeld = true;
        }
        m_primaryPausedForSecondary = false;
        break;
      case FingerRole::ActionButton:
        releaseActionButton(*ptr, pos, canceled);
        break;
      case FingerRole::DPad:
        clearDPad(ptr->elementId);
        break;
      default:
        break;
    }

    m_fingers.remove(finger);
  }

  void cancelFinger(uint64_t finger) {
    if (auto ptr = m_fingers.ptr(finger))
      releaseFinger(finger, ptr->currentPos, true);
  }

  void cancelDirectTouchGestures() {
    setMouseOwner("directBuildPaint", MouseButton::Left, false);
    setMouseOwner("directBuildPaint", MouseButton::Right, false);
    if (m_primaryMouseHeld) {
      releaseDirectGestureAction(m_config.directTouchSingleAction, DirectTouchSingleOwner);
      m_primaryMouseHeld = false;
    }
    if (m_secondaryMouseHeld) {
      releaseDirectGestureAction(m_config.directTouchTwoFingerAction, DirectTouchTwoFingerOwner);
      m_secondaryMouseHeld = false;
    }

    m_primaryHeld = false;
    m_aimFinger = 0;
    m_primaryPausedForSecondary = false;
    m_secondaryHeld = false;
    m_secondaryFinger = 0;

    for (auto& pair : m_fingers) {
      if (pair.second.role == FingerRole::Aim || pair.second.role == FingerRole::SecondaryHold || pair.second.role == FingerRole::SuppressedTap) {
        pair.second.role = FingerRole::None;
        pair.second.directBuildPaint = false;
      }
    }
  }

  MobileTouchAction dpadAction(MobileTouchElement const& element, String const& direction) const {
    if (direction == "up")
      return element.upAction;
    if (direction == "down")
      return element.downAction;
    if (direction == "left")
      return element.leftAction;
    if (direction == "right")
      return element.rightAction;
    return {};
  }

  String dpadDirection(MobileTouchElement const& element, Vec2F const& pos) const {
    Vec2F delta = pos - elementCenter(element);
    float radius = controlRadius() * std::clamp(element.size, 0.45f, 2.4f);
    if (delta.magnitude() < radius * 0.25f)
      return {};
    if (std::abs(delta[0]) > std::abs(delta[1]))
      return delta[0] > 0.0f ? "right" : "left";
    return delta[1] > 0.0f ? "down" : "up";
  }

  void updateDPadFinger(FingerState& state, Vec2F const& pos) {
    auto element = findElement(state.elementId);
    if (!element)
      return;

    String direction = dpadDirection(*element, pos);
    String activeId = direction.empty() ? String() : state.elementId + ":" + direction;
    for (auto const& candidate : {"up", "down", "left", "right"}) {
      String id = state.elementId + ":" + candidate;
      if (id != activeId && m_dpadHeld.contains(id)) {
        m_dpadHeld.remove(id);
        setAction(dpadAction(*element, candidate), id, false);
      }
    }

    if (!activeId.empty() && !m_dpadHeld.contains(activeId)) {
      m_dpadHeld.add(activeId);
      MobileTouchAction action = dpadAction(*element, direction);
      setAction(action, activeId, true);
      if (action.kind == MobileTouchActionKind::MouseWheelUp || action.kind == MobileTouchActionKind::MouseWheelDown)
        m_nextDPadWheelMs[activeId] = Time::monotonicMilliseconds() + 180;
    }
  }

  void updateAimJoystickFinger(FingerState& state, Vec2F const& pos) {
    state.currentPos = pos;
    float radius = controlRadius();
    if (auto element = findElement(state.elementId))
      radius *= std::clamp(element->size, 0.45f, 2.4f);

    Vec2F delta = pos - m_aimJoystickOrigin;
    float mag = delta.magnitude();
    if (mag > radius)
      delta = delta / mag * radius;

    m_aimJoystickCurrent = m_aimJoystickOrigin + delta;
    float normMag = delta.magnitude() / radius;
    float dz = std::clamp(m_config.deadzone, 0.0f, 0.9f);
    if (normMag < dz) {
      m_aimVec = {};
    } else {
      float scaled = (normMag - dz) / std::max(0.001f, 1.0f - dz);
      float deltaMag = delta.magnitude();
      m_aimVec = deltaMag > 0.0001f ? (delta / deltaMag) * std::clamp(scaled, 0.0f, 1.0f) : Vec2F{};
    }
  }

  void clearDPad(String const& elementId) {
    if (auto element = findElement(elementId)) {
      for (auto const& candidate : {"up", "down", "left", "right"}) {
        String id = elementId + ":" + candidate;
        if (m_dpadHeld.contains(id)) {
          m_dpadHeld.remove(id);
          setAction(dpadAction(*element, candidate), id, false);
        }
      }
    }
  }

  void repeatDPadWheelActions() {
    int64_t now = Time::monotonicMilliseconds();
    for (auto const& held : m_dpadHeld.values()) {
      auto next = m_nextDPadWheelMs.value(held, 0);
      if (next > now)
        continue;

      auto pieces = held.split(":");
      if (pieces.size() != 2)
        continue;
      if (auto element = findElement(pieces[0])) {
        MobileTouchAction action = dpadAction(*element, pieces[1]);
        if (action.kind == MobileTouchActionKind::MouseWheelUp || action.kind == MobileTouchActionKind::MouseWheelDown) {
          setAction(action, held, true);
          m_nextDPadWheelMs[held] = now + 130;
        }
      }
    }
  }

  bool hasActiveUiPointer() const {
    for (auto const& pair : m_fingers.pairs()) {
      if (pair.second.role == FingerRole::UiPointer)
        return true;
    }
    return false;
  }

  void emitActionEdges() {
    if (m_hasPendingSnapScreenPos) {
      m_hasPendingSnapScreenPos = false;
      emitMouseMove(m_pendingSnapScreenPos);
    }
    bool dash = m_dashActive;
    setKeyOwner("joystick:right", Key::D, !dash && m_moveVec[0] > 0.30f);
    setKeyOwner("joystick:left", Key::A, !dash && m_moveVec[0] < -0.30f);
    setKeyOwner("joystick:up", Key::W, m_moveVec[1] < -0.30f);
    setKeyOwner("joystick:down", Key::S, m_moveVec[1] > 0.30f);
    updateVirtualAimTarget();
    if (m_aimJoystickActive)
      updateAimAttack();
    applyAutoAimAndTurn();
    releaseExpiredPulsedActions();
    processMacroEvents();
    updateBodyTech();
    repeatActionButtons();
    repeatDPadWheelActions();

    if (m_primaryHeld && !m_primaryMouseHeld && !m_secondaryMouseHeld) {
      m_primaryMouseHeld = true;
      emitMouseMove(m_primaryTouchPos);
      pressDirectGestureAction(m_config.directTouchSingleAction, DirectTouchSingleOwner);
    } else if (!m_primaryHeld && m_primaryMouseHeld) {
      m_primaryMouseHeld = false;
      releaseDirectGestureAction(m_config.directTouchSingleAction, DirectTouchSingleOwner);
    }
  }

  void applyAutoAimAndTurn() {
    if (hasActiveUiPointer())
      return;
    int64_t now = Time::monotonicMilliseconds();
    bool autoAimArmed = m_config.revamped && (m_autoAimActive || m_combatState.manualTargetLocked)
        && m_gameplayActive && !m_interfaceObstructed && m_combatState.inWorld;
    bool manualOverride = (now < m_manualAimUntilMs)
        || (m_aimJoystickActive && m_aimVec.magnitudeSquared() > 0.0001f);

    bool locked = autoAimArmed && m_combatState.combatItemEquipped
        && !m_combatState.manualAimBlocked && m_combatState.hasLockTarget && !manualOverride;

    Vec2F canvas = canvasSize();
    if (locked) {
      Vec2F targetScreen = toScreenSpace(m_combatState.targetScreenPos);
      targetScreen[0] = std::clamp(targetScreen[0], 0.0f, canvas[0]);
      targetScreen[1] = std::clamp(targetScreen[1], 0.0f, canvas[1]);
      if (!m_hasSmoothedLockPos || (targetScreen - m_smoothedLockScreenPos).magnitudeSquared() > 14400.0f) {
        m_smoothedLockScreenPos = targetScreen;
        m_hasSmoothedLockPos = true;
      } else {
        m_smoothedLockScreenPos += (targetScreen - m_smoothedLockScreenPos) * 0.45f;
      }
      if (!m_hasCursorInputPosition || (m_smoothedLockScreenPos - toScreenSpace(m_cursorInputPosition)).magnitudeSquared() >= 2.25f) {
        emitMouseMove(m_smoothedLockScreenPos);
        if (m_primaryHeld && m_config.directTouchGestureMode == DirectTouchGestureMode::Touchpad)
          m_primaryTouchPos = m_smoothedLockScreenPos;
      }
    } else {
      m_hasSmoothedLockPos = false;
    }

    bool manualRightHeld = m_mouseHoldCounts.value(MouseButton::Right, 0) > (m_autoAttackRightHeld ? 1u : 0u);
    bool manualLeftHeld = m_mouseHoldCounts.value(MouseButton::Left, 0) > (m_autoAttackMouseHeld ? 1u : 0u);
    bool canAutoAttack = autoAimArmed && m_config.autoAttackOnLock
        && m_combatState.combatItemEquipped && !m_combatState.manualAimBlocked
        && m_combatState.hasLockTarget && m_combatState.targetInAutoAttackRange
        && !m_primaryHeld && !m_secondaryHeld && !manualRightHeld && !manualLeftHeld
        && now >= m_autoAttackSuppressUntilMs;

    bool wantLeft = canAutoAttack && (m_combatState.primaryWeapon || !m_combatState.altWeapon);
    bool wantRight = canAutoAttack && m_combatState.altWeapon;

    if (canAutoAttack && m_combatState.chargeWeaponEquipped) {
      if (m_chargeCycleStartMs == 0)
        m_chargeCycleStartMs = now;
      bool wantHold = ((now - m_chargeCycleStartMs) % 680) < 520;
      setMouseOwner("autoAttack", MouseButton::Left, wantLeft && wantHold);
      setMouseOwner("autoAttackRight", MouseButton::Right, wantRight && wantHold);
    } else if (canAutoAttack && m_combatState.semiAutoWeaponEquipped) {
      if (m_chargeCycleStartMs == 0)
        m_chargeCycleStartMs = now;
      bool wantHold = ((now - m_chargeCycleStartMs) % 240) < 140;
      setMouseOwner("autoAttack", MouseButton::Left, wantLeft && wantHold);
      setMouseOwner("autoAttackRight", MouseButton::Right, wantRight && wantHold);
    } else {
      m_chargeCycleStartMs = 0;
      setMouseOwner("autoAttack", MouseButton::Left, wantLeft);
      setMouseOwner("autoAttackRight", MouseButton::Right, wantRight);
    }

    if (!locked && m_config.autoTurnWithMovement && m_config.revamped
        && m_gameplayActive && !m_interfaceObstructed && m_combatState.inWorld
        && !m_combatState.manualAimBlocked && !manualOverride) {
      float moveX = (!m_dashActive && std::abs(m_moveVec[0]) > 0.28f)
          ? m_moveVec[0]
          : (m_keyHoldCounts.value(Key::D, 0) > 0 && m_keyHoldCounts.value(Key::A, 0) == 0 ? 1.0f
              : (m_keyHoldCounts.value(Key::A, 0) > 0 && m_keyHoldCounts.value(Key::D, 0) == 0 ? -1.0f : 0.0f));
      if (std::abs(moveX) > 0.28f) {
        int wantDir = moveX > 0.0f ? 1 : -1;
        Vec2F playerScreen = toScreenSpace(m_combatState.playerScreenPos);
        Vec2F cursorScreen = m_hasCursorInputPosition ? toScreenSpace(m_cursorInputPosition) : playerScreen;
        float dx = cursorScreen[0] - playerScreen[0];
        if ((wantDir > 0 && dx < 18.0f) || (wantDir < 0 && dx > -18.0f)) {
          float offsetDist = std::clamp(std::abs(dx), std::max(140.0f, controlRadius() * 2.4f), std::max(160.0f, canvas[0] * 0.35f));
          float aimY = m_hasCursorInputPosition
              ? std::clamp(cursorScreen[1], playerScreen[1] - controlRadius() * 1.8f, playerScreen[1] + controlRadius() * 1.4f)
              : playerScreen[1];
          Vec2F turnedScreen{
            std::clamp(playerScreen[0] + wantDir * offsetDist, 0.0f, canvas[0]),
            std::clamp(aimY, 0.0f, canvas[1])
          };
          if (!m_hasCursorInputPosition || (turnedScreen - toScreenSpace(m_cursorInputPosition)).magnitudeSquared() >= 4.0f) {
            emitMouseMove(turnedScreen);
            if (m_primaryHeld && m_config.directTouchGestureMode == DirectTouchGestureMode::Touchpad)
              m_primaryTouchPos = turnedScreen;
          }
        }
      }
    }
  }

  void ensureAimTarget() {
    if (m_hasAimJoystickTarget)
      return;

    Vec2F canvas = canvasSize();
    if (m_hasCursorInputPosition)
      m_aimJoystickTarget = toScreenSpace(m_cursorInputPosition);
    else
      m_aimJoystickTarget = {canvas[0] * 0.5f, canvas[1] * 0.5f};
    m_hasAimJoystickTarget = true;
  }

  bool aimJoystickPrecise() const {
    if (auto element = findElement(m_aimJoystickElementId))
      return element->preciseAim;
    return false;
  }

  bool directionalAimActive() const {
    return m_aimJoystickActive && !aimJoystickPrecise();
  }

  float directionalAimRadius() const {
    Vec2F canvas = inputCanvasSize();
    return std::max(1.0f, std::min(canvas[0], canvas[1]) * 0.32f * std::clamp(m_config.directionalAimRadiusScale, 0.5f, 2.2f));
  }

  void emitDirectionalAim(Vec2F const& screenDirection, float deflection, bool cursorVisible) {
    Vec2F inputDirection{screenDirection[0], -screenDirection[1]};
    emitEvent(DirectionalAimEvent{inputDirection * deflection, directionalAimRadius(), cursorVisible});
  }

  Vec2F screenGyroVelocity() const {
    float gx = m_gyroInput[0];
    float gy = m_gyroInput[1];

    switch (m_gyroOrientation) {
      case SDL_ORIENTATION_LANDSCAPE:
        return {-gy, gx};
      case SDL_ORIENTATION_LANDSCAPE_FLIPPED:
        return {gy, -gx};
      case SDL_ORIENTATION_PORTRAIT_FLIPPED:
        return {-gx, -gy};
      case SDL_ORIENTATION_PORTRAIT:
      case SDL_ORIENTATION_UNKNOWN:
      default:
        return {gx, gy};
    }
  }

  Vec2F gyroAimDelta(int64_t now) {
    if (!m_config.gyroEnabled || !m_gyroRuntimeEnabled || !m_hasGyroInput || now - m_lastGyroInputMs > 90)
      return {};
    if (m_primaryHeld || m_secondaryHeld) {
      m_lastGyroFrameMs = now;
      return {};
    }

    if (m_lastGyroFrameMs == 0) {
      m_lastGyroFrameMs = now;
      return {};
    }

    float dt = std::clamp((float)(now - m_lastGyroFrameMs) / 1000.0f, 0.0f, 0.05f);
    m_lastGyroFrameMs = now;
    if (dt <= 0.0f)
      return {};

    Vec2F omega = screenGyroVelocity();
    float deadzone = 0.015f;
    if (std::abs(omega[0]) < deadzone)
      omega[0] = 0.0f;
    if (std::abs(omega[1]) < deadzone)
      omega[1] = 0.0f;
    if (omega.magnitudeSquared() <= 0.0001f)
      return {};

    float pixelsPerRadian = controlRadius() * 5.0f * std::clamp(m_config.gyroSensitivity, 0.10f, 12.0f);
    Vec2F delta{-omega[1] * pixelsPerRadian * dt, omega[0] * pixelsPerRadian * dt};
    if (m_config.gyroInvertX)
      delta[0] = -delta[0];
    if (m_config.gyroInvertY)
      delta[1] = -delta[1];
    return delta;
  }

  void updateVirtualAimTarget() {
    int64_t now = Time::monotonicMilliseconds();
    Vec2F delta;

    if (m_aimJoystickActive && m_aimVec.magnitudeSquared() > 0.0001f) {
      float sensitivity = 1.0f;
      if (auto element = findElement(m_aimJoystickElementId))
        sensitivity = std::clamp(element->aimSensitivity, 0.25f, 4.0f);
      if (!aimJoystickPrecise()) {
        m_lastAimFrameMs = 0;
        float deflection = std::clamp(m_aimVec.magnitude(), 0.0f, 1.0f);
        Vec2F direction = m_aimVec / std::max(0.0001f, m_aimVec.magnitude());
        emitDirectionalAim(direction, deflection, m_config.joystickAimCursorEnabled);
        return;
      } else {
        float dt = (m_lastAimFrameMs > 0 && now > m_lastAimFrameMs)
            ? std::clamp((float)(now - m_lastAimFrameMs) / 1000.0f, 1.0f / 240.0f, 0.05f)
            : (1.0f / 60.0f);
        m_lastAimFrameMs = now;
        float mag = std::clamp(m_aimVec.magnitude(), 0.0f, 1.0f);
        Vec2F dir = m_aimVec / std::max(0.0001f, mag);
        float curved = std::pow(mag, 2.1f);
        float pixelsPerSec = controlRadius() * 14.0f * sensitivity;
        delta += dir * (curved * pixelsPerSec * dt);
      }
    } else {
      m_lastAimFrameMs = 0;
    }

    delta += gyroAimDelta(now);
    if (delta.magnitudeSquared() <= 0.0001f)
      return;

    ensureAimTarget();
    Vec2F canvas = canvasSize();
    m_aimJoystickTarget += delta;
    m_aimJoystickTarget[0] = std::clamp(m_aimJoystickTarget[0], 0.0f, canvas[0]);
    m_aimJoystickTarget[1] = std::clamp(m_aimJoystickTarget[1], 0.0f, canvas[1]);
    m_hasAimJoystickTarget = true;
    syncVirtualAimCursor(true, m_config.joystickAimCursorEnabled);
  }

  void repeatActionButtons() {
    int64_t now = Time::monotonicMilliseconds();
    for (auto const& pair : m_fingers.pairs()) {
      auto const& state = pair.second;
      if (state.role != FingerRole::ActionButton || state.pressMode != MobileTouchPressMode::Repeat)
        continue;
      auto next = m_nextActionRepeatMs.value(state.elementId, 0);
      if (next > now)
        continue;
      startPulsedAction(state.action, state.elementId);
      m_nextActionRepeatMs[state.elementId] = now + 110;
    }
  }

  static bool isWheelAction(MobileTouchAction const& action) {
    return action.kind == MobileTouchActionKind::ActionWheel
        || action.kind == MobileTouchActionKind::InventoryWheel
        || action.kind == MobileTouchActionKind::ManipulatorWheel;
  }

  static ActionWheelType actionWheelTypeFor(MobileTouchAction const& action) {
    return action.kind == MobileTouchActionKind::InventoryWheel ? ActionWheelType::Inventory : ActionWheelType::Actions;
  }

  void pressActionButton(MobileTouchElement const& element) {
    m_heldElements.add(element.id);
    pulseHaptic(26, 225, 18);
    if (element.action.kind == MobileTouchActionKind::BodyTech) {
      if (!m_dashActive) {
        // Suspend this stick's held direction so the tech sees two taps.
        setKeyOwner("joystick:left", Key::A, false);
        setKeyOwner("joystick:right", Key::D, false);
        bool left = std::abs(m_moveVec[0]) > 0.30f ? m_moveVec[0] < 0 : m_facingLeft;
        m_dashKey = left ? Key::A : Key::D;
        m_dashActive = true;
        m_dashPhase = 0;
        m_dashPhaseFrame = m_inputFrame;
        m_dashNextMs = Time::monotonicMilliseconds() + MacroKeyGapMs;
      }
      return;
    }
    if (element.action.kind == MobileTouchActionKind::TouchAimModeCycle) {
      m_touchAimMode = (m_touchAimMode + 1) % 4;
      updateAimAttack();
      return;
    }
    if (element.action.kind == MobileTouchActionKind::OverlayVisibilityCycle) {
      bool wasHidden = m_overlayVisibility == 2;
      cancelAll();
      m_heldElements.add(element.id);
      m_overlayVisibility = (m_overlayVisibility + 1) % 3;
      if (wasHidden != (m_overlayVisibility == 2)) {
        if (m_hudVisibilityHandler)
          m_hudVisibilityHandler(m_overlayVisibility != 2);
        else
          startPulsedAction(keyAction(Key::F1), "touchHudVisibility");
      }
      return;
    }
    if (element.action.kind == MobileTouchActionKind::GyroToggle) {
      if (m_gyroAvailable && m_config.gyroEnabled) {
        m_gyroRuntimeEnabled = !m_gyroRuntimeEnabled;
        m_lastGyroFrameMs = 0;
        if (m_gyroRuntimeEnabled)
          ensureAimTarget();
      }
      return;
    }
    if (element.action.kind == MobileTouchActionKind::AutoAimToggle) {
      m_autoAimActive = !m_autoAimActive;
      if (!m_autoAimActive)
        setMouseOwner("autoAttack", MouseButton::Left, false);
      return;
    }
    if (element.action.kind == MobileTouchActionKind::PauseToggle) {
      if (m_pauseToggleHandler)
        m_pauseToggleHandler();
      else
        startPulsedAction(keyAction(Key::Escape), element.id);
      return;
    }
    if (element.action.kind == MobileTouchActionKind::ManipulatorWheel) {
      m_manipulatorWheelActive = true;
      m_manipulatorWheelAnchor = element.position;
      if (m_manipulatorWheelHandler)
        m_manipulatorWheelHandler(true, false, false, {}, element.position);
      return;
    }
    if (isWheelAction(element.action)) {
      emitEvent(ActionWheelEvent{true, false, false, {}, actionWheelTypeFor(element.action)});
      return;
    }

    if (element.pressMode == MobileTouchPressMode::Toggle) {
      if (m_toggledElements.contains(element.id)) {
        m_toggledElements.remove(element.id);
        setAction(element.action, element.id, false);
      } else {
        m_toggledElements.add(element.id);
        setAction(element.action, element.id, !m_interfaceObstructed || !m_config.revamped);
      }
    } else if (element.pressMode == MobileTouchPressMode::SinglePress) {
      startPulsedAction(element.action, element.id);
    } else if (element.pressMode == MobileTouchPressMode::Repeat) {
      startPulsedAction(element.action, element.id);
      m_nextActionRepeatMs[element.id] = Time::monotonicMilliseconds() + 110;
    } else {
      setAction(element.action, element.id, true);
    }
  }

  void releaseActionButton(FingerState const& state, Vec2F const& pos, bool canceled) {
    m_heldElements.remove(state.elementId);
    if (state.action.kind == MobileTouchActionKind::ManipulatorWheel) {
      m_manipulatorWheelActive = false;
      m_manipulatorWheelAnchor = {};
      if (canceled) {
        if (m_manipulatorWheelHandler)
          m_manipulatorWheelHandler(false, false, true, {}, state.wheelAnchor);
        return;
      }
      Vec2F delta = pos - state.startPos;
      float radius = std::clamp(controlRadius() * 1.15f, 44.0f, 88.0f);
      Vec2F dir{delta[0] / radius, -delta[1] / radius};
      int64_t now = Time::monotonicMilliseconds();
      if (state.wheelMoved || delta.magnitude() >= 18.0f) {
        pulseHaptic(34, 245, 18);
        if (m_manipulatorWheelHandler)
          m_manipulatorWheelHandler(false, true, false, dir, state.wheelAnchor);
      } else if (now - state.downTimeMs >= 380) {
        if (m_manipulatorWheelHandler)
          m_manipulatorWheelHandler(false, false, true, {}, state.wheelAnchor);
      }
      return;
    }
    if (isWheelAction(state.action)) {
      ActionWheelType wheelType = actionWheelTypeFor(state.action);
      if (canceled) {
        emitEvent(ActionWheelEvent{false, false, true, {}, wheelType});
        return;
      }
      Vec2F delta = pos - state.startPos;
      float radius = std::clamp(controlRadius() * 1.15f, 44.0f, 88.0f);
      Vec2F dir{delta[0] / radius, -delta[1] / radius};
      int64_t now = Time::monotonicMilliseconds();
      if (state.wheelMoved || delta.magnitude() >= 18.0f) {
        pulseHaptic(34, 245, 18);
        emitEvent(ActionWheelEvent{false, true, false, dir, wheelType});
      } else if (now - state.downTimeMs >= 380) {
        emitEvent(ActionWheelEvent{false, false, true, {}, wheelType});
      }
      return;
    }
    if (state.pressMode == MobileTouchPressMode::Hold)
      setAction(state.action, state.elementId, false);
    else if (state.pressMode == MobileTouchPressMode::Repeat) {
      m_nextActionRepeatMs.remove(state.elementId);
      cancelPulsedAction(state.elementId);
    }
  }

  void updateBodyTech() {
    auto now = Time::monotonicMilliseconds();
    if (!m_dashActive || m_dashPhaseFrame == m_inputFrame || now < m_dashNextMs)
      return;
    // Advance at most one edge per input frame. Catching up several timed
    // edges together would make a press disappear at low frame rates.
    bool down = m_dashPhase % 2 == 0;
    setKeyOwner("touchBodyTech", m_dashKey, down);
    m_dashPhaseFrame = m_inputFrame;
    m_dashNextMs = now + (down ? MacroKeyHoldMs : MacroKeyGapMs);
    if (++m_dashPhase == 4)
      m_dashActive = false;
  }

  // Owner tokens for the two direct-touch gestures (single-finger "Aim",
  // two-finger "SecondaryHold"): distinct from any element id since these
  // gestures aren't backed by a configured MobileTouchElement.
  static constexpr char const* DirectTouchSingleOwner = "directTouchSingle";
  static constexpr char const* DirectTouchTwoFingerOwner = "directTouchTwoFinger";

  // Press/release for the two configurable direct-touch gesture actions.
  // Mirrors pressActionButton/releaseActionButton's Hold-mode + GyroToggle
  // special case, but takes the action directly since there's no backing
  // element -- these gestures are always "press on finger-down, release on
  // finger-up" (no press-mode picker; that matches how they behaved before
  // being made configurable).
  void pressDirectGestureAction(MobileTouchAction const& action, char const* owner) {
    if (action.kind == MobileTouchActionKind::GyroToggle) {
      if (m_gyroAvailable && m_config.gyroEnabled) {
        m_gyroRuntimeEnabled = !m_gyroRuntimeEnabled;
        m_lastGyroFrameMs = 0;
        if (m_gyroRuntimeEnabled)
          ensureAimTarget();
      }
      return;
    }
    setAction(action, owner, true);
  }

  void releaseDirectGestureAction(MobileTouchAction const& action, char const* owner) {
    if (action.kind == MobileTouchActionKind::GyroToggle)
      return;
    setAction(action, owner, false);
  }

  void setKeyOwner(String const& owner, Key key, bool desired) {
    String token = owner + ":" + KeyNames.getRight(key);

    if (desired && !m_keyActionOwners.contains(token)) {
      m_keyActionOwners.add(token);
      unsigned count = m_keyHoldCounts.value(key, 0);
      m_keyHoldCounts.set(key, count + 1);
      if (count == 0)
        emitEvent(KeyDownEvent{key, noMods()});
    } else if (!desired && m_keyActionOwners.contains(token)) {
      m_keyActionOwners.remove(token);
      unsigned count = m_keyHoldCounts.value(key, 0);
      if (count <= 1) {
        m_keyHoldCounts.remove(key);
        emitEvent(KeyUpEvent{key});
      } else {
        m_keyHoldCounts.set(key, count - 1);
      }
    }
  }

  void setMouseOwner(String const& owner, MouseButton button, bool desired) {
    bool isAutoAttackOwner = (owner == "autoAttack" || owner == "autoAttackRight");
    if (owner == "autoAttack" && button == MouseButton::Left)
      m_autoAttackMouseHeld = desired;
    else if (owner == "autoAttackRight" && button == MouseButton::Right)
      m_autoAttackRightHeld = desired;
    else if (desired && (button == MouseButton::Left || button == MouseButton::Right)) {
      setMouseOwner("autoAttack", MouseButton::Left, false);
      setMouseOwner("autoAttackRight", MouseButton::Right, false);
    }

    String token = owner + ":" + MouseButtonNames.getRight(button);

    if (desired && !m_mouseActionOwners.contains(token)) {
      m_mouseActionOwners.add(token);
      unsigned count = m_mouseHoldCounts.value(button, 0);
      m_mouseHoldCounts.set(button, count + 1);
      if (count == 0) {
        if (directionalAimActive())
          updateVirtualAimTarget();
        else
          syncVirtualAimCursor(false, m_config.joystickAimCursorEnabled);
        emitEvent(MouseButtonDownEvent{button, mouseActionPosition()});
      }
    } else if (!desired && m_mouseActionOwners.contains(token)) {
      m_mouseActionOwners.remove(token);
      unsigned count = m_mouseHoldCounts.value(button, 0);
      if (count <= 1) {
        m_mouseHoldCounts.remove(button);
        if (directionalAimActive())
          updateVirtualAimTarget();
        else
          syncVirtualAimCursor(false, m_config.joystickAimCursorEnabled);
        emitEvent(MouseButtonUpEvent{button, mouseActionPosition()});
      } else {
        m_mouseHoldCounts.set(button, count - 1);
      }
      if (!isAutoAttackOwner && (button == MouseButton::Left || button == MouseButton::Right))
        m_autoAttackSuppressUntilMs = Time::monotonicMilliseconds() + 320;
    }
  }

  void setAction(MobileTouchAction const& action, String const& owner, bool desired) {
    if (action.kind == MobileTouchActionKind::Key) {
      setKeyOwner(owner, action.key, desired);
    } else if (action.kind == MobileTouchActionKind::KeyMacro) {
      if (action.macroSequential) {
        // Sequence macro: on trigger, schedule an ordered run of key taps.
        // Releasing is a no-op — the run completes on its own timeline.
        if (desired && !action.keys.empty() && !hasActiveMacro(owner))
          enqueueMacro(action.keys, owner);
      } else {
        // Chord macro: hold every key down together for the button's lifetime.
        for (auto key : action.keys)
          setKeyOwner(owner, key, desired);
      }
    } else if (action.kind == MobileTouchActionKind::MouseButton) {
      setMouseOwner(owner, action.mouseButton, desired);
    } else if (desired && action.kind == MobileTouchActionKind::MouseWheelUp) {
      syncVirtualAimCursor(false, m_config.joystickAimCursorEnabled);
      emitEvent(MouseWheelEvent{MouseWheel::Up, mouseActionPosition()});
    } else if (desired && action.kind == MobileTouchActionKind::MouseWheelDown) {
      syncVirtualAimCursor(false, m_config.joystickAimCursorEnabled);
      emitEvent(MouseWheelEvent{MouseWheel::Down, mouseActionPosition()});
    }
  }

  bool actionNeedsRelease(MobileTouchAction const& action) const {
    // Sequence macros self-terminate, so they don't need a paired release.
    if (action.kind == MobileTouchActionKind::KeyMacro)
      return !action.macroSequential;
    return action.kind == MobileTouchActionKind::Key || action.kind == MobileTouchActionKind::MouseButton;
  }

  // --- Sequential macro playback ---------------------------------------------
  // A macro run is expanded into a list of timed key up/down events. Each key in
  // the sequence is pressed for MacroKeyHoldMs then released, with MacroKeyGapMs
  // before the next key. Every key instance gets a unique owner token so it plays
  // through setKeyOwner's reference counting and coexists with other held keys.
  static constexpr int64_t MacroKeyHoldMs = 45;
  static constexpr int64_t MacroKeyGapMs = 55;

  int64_t macroRunDurationMs(size_t keyCount) const {
    return (int64_t)keyCount * (MacroKeyHoldMs + MacroKeyGapMs);
  }

  bool hasActiveMacro(String const& owner) const {
    String prefix = owner + "#macro";
    for (auto const& event : m_macroEvents) {
      if (event.ownerToken.beginsWith(prefix))
        return true;
    }
    return false;
  }

  void enqueueMacro(List<Key> const& keys, String const& owner) {
    int64_t base = Time::monotonicMilliseconds();
    int64_t instance = ++m_macroInstanceCounter;
    int64_t cursor = base;
    size_t step = 0;
    for (auto key : keys) {
      String token = strf("{}#macro{}#{}", owner, instance, step);
      m_macroEvents.append(MacroKeyEvent{key, true, cursor, token});
      m_macroEvents.append(MacroKeyEvent{key, false, cursor + MacroKeyHoldMs, token});
      cursor += MacroKeyHoldMs + MacroKeyGapMs;
      ++step;
    }
  }

  void processMacroEvents() {
    if (m_macroEvents.empty())
      return;

    int64_t now = Time::monotonicMilliseconds();
    List<MacroKeyEvent> pending;
    for (auto const& event : m_macroEvents) {
      if (event.atMs <= now)
        setKeyOwner(event.ownerToken, event.key, event.down);
      else
        pending.append(event);
    }
    m_macroEvents = std::move(pending);
  }

  void startPulsedAction(MobileTouchAction const& action, String const& owner) {
    setAction(action, owner, true);
    if (!actionNeedsRelease(action))
      return;

    m_pulsedActions[owner] = action;
    m_pulsedActionReleaseMs[owner] = Time::monotonicMilliseconds() + 55;
  }

  void cancelPulsedAction(String const& owner) {
    if (auto action = m_pulsedActions.ptr(owner))
      setAction(*action, owner, false);
    m_pulsedActions.remove(owner);
    m_pulsedActionReleaseMs.remove(owner);
  }

  void releaseExpiredPulsedActions() {
    int64_t now = Time::monotonicMilliseconds();
    StringList expired;
    for (auto const& pair : m_pulsedActionReleaseMs.pairs()) {
      if (pair.second <= now)
        expired.append(pair.first);
    }

    for (auto const& owner : expired)
      cancelPulsedAction(owner);
  }

  void clearPulsedActions() {
    StringList owners;
    for (auto const& pair : m_pulsedActions.pairs())
      owners.append(pair.first);

    for (auto const& owner : owners)
      cancelPulsedAction(owner);
  }

  void syncVirtualAimCursor(bool force = false, bool cursorVisible = true) {
    if (!m_hasAimJoystickTarget)
      return;

    Vec2F inputPosition = toInputSpace(m_aimJoystickTarget);
    if (!force && m_hasCursorInputPosition && (inputPosition - m_cursorInputPosition).magnitudeSquared() <= 0.01f)
      return;

    m_cursorInputPosition = inputPosition;
    m_hasCursorInputPosition = true;
    emitEvent(MouseMoveEvent{{0, 0}, m_cursorInputPosition, cursorVisible});
  }

  Vec2F mouseActionPosition() const {
    return m_hasCursorInputPosition ? m_cursorInputPosition : m_lastPointerInput;
  }

  void emitMouseMove(Vec2F const& pos) {
    m_cursorInputPosition = toInputSpace(pos);
    m_hasCursorInputPosition = true;
    m_aimJoystickTarget = pos;
    m_hasAimJoystickTarget = true;
    emitEvent(MouseMoveEvent{{0, 0}, m_cursorInputPosition, true});
  }

  void emitMouseDown(Vec2F const& pos, MouseButton button = MouseButton::Left) {
    emitEvent(MouseButtonDownEvent{button, toInputSpace(pos)});
  }

  void emitMouseUp(Vec2F const& pos, MouseButton button = MouseButton::Left) {
    emitEvent(MouseButtonUpEvent{button, toInputSpace(pos)});
  }

  void emitMouseClick(Vec2F const& pos, MouseButton button = MouseButton::Left) {
    emitMouseDown(pos, button);
    emitMouseUp(pos, button);
  }

  void emitEvent(InputEvent const& event) {
    m_generatedEvents.append(event);
  }

  // A deferred label to be drawn (with a contrast outline) after the inversion
  // blended shape pass has completed. Text can't use the inversion blend, so its
  // draw commands must land under ImGui's default blend state.
  struct OverlayLabel {
    ImVec2 pos;
    String text;
  };

  // ImGui render callback that switches OpenGL to the inversion (difference)
  // blend used for the always-visible button geometry. This is the same blend
  // Minecraft uses for its crosshair: result.rgb = src*(1-dst) + dst*(1-src),
  // which for a white source yields 1-dst, the negative of the background.
  static void applyContrastBlendCallback(ImDrawList const*, ImDrawCmd const*) {
    glBlendEquation(GL_FUNC_ADD);
    glBlendFuncSeparate(GL_ONE_MINUS_DST_COLOR, GL_ONE_MINUS_SRC_COLOR, GL_ONE, GL_ZERO);
  }

  // Draws text with a solid dark outline behind a light glyph so labels stay
  // legible on any background (light glyph shows on dark scenery, dark outline
  // shows on light scenery) — the touch-control analogue of Minecraft's
  // drop-shadowed HUD text.
  static void drawLabelWithOutline(ImDrawList* draw, ImVec2 pos, char const* text, ImU32 color, ImU32 outline) {
    static ImVec2 const offsets[8] = {
      {-1.0f, -1.0f}, {0.0f, -1.0f}, {1.0f, -1.0f},
      {-1.0f,  0.0f},                {1.0f,  0.0f},
      {-1.0f,  1.0f}, {0.0f,  1.0f}, {1.0f,  1.0f}
    };
    for (auto const& o : offsets)
      draw->AddText(ImVec2(pos.x + o.x, pos.y + o.y), outline, text);
    draw->AddText(pos, color, text);
  }

  static void drawButton(ImDrawList* draw, ImVec2 center, float radius, bool held, char const* label, ImU32 base, ImU32 fill, float thickness, std::vector<OverlayLabel>& labels) {
    draw->AddCircle(center, radius, base, 48, thickness);
    if (held)
      draw->AddCircleFilled(center, radius, fill, 32);
    labels.push_back({ImVec2(center.x - radius * 0.2f, center.y - radius * 0.35f), label});
  }

  void drawDPad(ImDrawList* draw, ImVec2 center, float radius, String const& id, ImU32 base, ImU32 fill, float thickness, std::vector<OverlayLabel>& labels) const {
    float arm = radius * 0.42f;
    auto drawArm = [&](char const* suffix, ImVec2 c, char const* label) {
      String heldId = id + ":" + suffix;
      bool held = m_dpadHeld.contains(heldId);
      draw->AddRect(ImVec2(c.x - arm, c.y - arm), ImVec2(c.x + arm, c.y + arm), base, arm * 0.25f, 0, thickness);
      if (held)
        draw->AddRectFilled(ImVec2(c.x - arm, c.y - arm), ImVec2(c.x + arm, c.y + arm), fill, arm * 0.25f);
      labels.push_back({ImVec2(c.x - arm * 0.22f, c.y - arm * 0.38f), label});
    };

    drawArm("up", ImVec2(center.x, center.y - arm * 1.25f), launcherTextStatic("touchElement.dpadUp", "W").utf8Ptr());
    drawArm("down", ImVec2(center.x, center.y + arm * 1.25f), launcherTextStatic("touchElement.dpadDown", "S").utf8Ptr());
    drawArm("left", ImVec2(center.x - arm * 1.25f, center.y), launcherTextStatic("touchElement.dpadLeft", "A").utf8Ptr());
    drawArm("right", ImVec2(center.x + arm * 1.25f, center.y), launcherTextStatic("touchElement.dpadRight", "D").utf8Ptr());
  }

  Vec2U* m_windowSize;
  Vec2U* m_renderCanvasSize = nullptr;
  [[maybe_unused]] float* m_displayScalePtr = nullptr;
  SafeAreaInsets* m_safeAreaPtr = nullptr;
  std::function<void(bool)> m_hudVisibilityHandler;
  std::function<void()> m_pauseToggleHandler;
  std::function<void(bool, bool, bool, Vec2F const&, Vec2F const&)> m_manipulatorWheelHandler;
  std::function<void(int, int)> m_hapticHandler;
  std::function<bool(Vec2F const&)> m_uiScrollHitTest;
  std::function<uintptr_t(String const&)> m_textureLoader;
  bool m_interfaceObstructed = false;
  bool m_facingLeft = false;
  bool m_dashActive = false;
  Key m_dashKey = Key::D;
  unsigned m_dashPhase = 0;
  uint64_t m_inputFrame = 0;
  uint64_t m_dashPhaseFrame = 0;
  int64_t m_dashNextMs = 0;
  unsigned m_hotbarGroup = 0;
  unsigned m_touchAimMode = 0;
  unsigned m_overlayVisibility = 0;
  MobileTouchConfig m_config;
  bool m_gameplayActive = true;
  std::vector<MobileTouchElement> m_elements = defaultTouchElements();
  bool m_gyroAvailable = true;
  List<InputEvent> m_generatedEvents;

  StableHashMap<uint64_t, FingerState> m_fingers;
  StringSet m_heldElements;
  StringSet m_toggledElements;
  StringSet m_dpadHeld;
  StringMap<int64_t> m_nextDPadWheelMs;
  StringMap<int64_t> m_nextActionRepeatMs;
  StringMap<MobileTouchAction> m_pulsedActions;
  StringMap<int64_t> m_pulsedActionReleaseMs;
  StringSet m_keyActionOwners;
  HashMap<Key, unsigned> m_keyHoldCounts;
  StringSet m_mouseActionOwners;
  HashMap<MouseButton, unsigned> m_mouseHoldCounts;

  struct MacroKeyEvent {
    Key key;
    bool down;
    int64_t atMs;
    String ownerToken;
  };
  List<MacroKeyEvent> m_macroEvents;
  int64_t m_macroInstanceCounter = 0;

  bool m_joystickActive = false;
  uint64_t m_joystickFinger = 0;
  uint64_t m_aimFinger = 0;
  String m_joystickElementId;
  Vec2F m_joystickOrigin;
  Vec2F m_joystickCurrent;
  Vec2F m_moveVec;

  bool m_aimJoystickActive = false;
  uint64_t m_aimJoystickFinger = 0;
  String m_aimJoystickElementId;
  Vec2F m_aimJoystickOrigin;
  Vec2F m_aimJoystickCurrent;
  Vec2F m_aimJoystickTarget;
  Vec2F m_aimVec;
  bool m_hasAimJoystickTarget = false;
  std::array<float, 3> m_gyroInput{};
  bool m_hasGyroInput = false;
  bool m_gyroRuntimeEnabled = false;
  int64_t m_lastGyroInputMs = 0;
  int64_t m_lastGyroFrameMs = 0;
  SDL_DisplayOrientation m_gyroOrientation = SDL_ORIENTATION_UNKNOWN;

  bool m_primaryHeld = false;
  bool m_primaryMouseHeld = false;
  Vec2F m_primaryTouchPos;
  Vec2F m_primaryFingerRawPos;
  bool m_primaryPausedForSecondary = false;
  int64_t m_lastAimFrameMs = 0;

  bool m_secondaryHeld = false;
  bool m_secondaryMouseHeld = false;
  uint64_t m_secondaryFinger = 0;
  Vec2F m_secondaryTouchPos;
  Vec2F m_lastPointerInput;
  Vec2F m_cursorInputPosition;
  bool m_hasCursorInputPosition = false;

  int m_hotbarSlot = -1;
  String m_hotbarSliderElementId;
  MobileCombatState m_combatState;
  std::function<bool(Vec2F const&)> m_hudHitTest;
  std::function<bool(Vec2F const&)> m_interactTapHandler;
  bool m_autoAimActive = true;
  int64_t m_manualAimUntilMs = 0;
  int64_t m_autoAttackSuppressUntilMs = 0;
  bool m_autoAttackMouseHeld = false;
  bool m_autoAttackRightHeld = false;
  Vec2F m_smoothedLockScreenPos{};
  bool m_hasSmoothedLockPos = false;
  int64_t m_chargeCycleStartMs = 0;
  int64_t m_aimSemiCycleStartMs = 0;
  bool m_manipulatorWheelActive = false;
  Vec2F m_manipulatorWheelAnchor{};
  int64_t m_lastHapticMs = 0;
  Vec2F m_pendingSnapScreenPos{};
  bool m_hasPendingSnapScreenPos = false;
  int64_t m_cursorSnapHighlightUntilMs = 0;

};


class MobileGamepadInputAdapter::Impl {
public:
  explicit Impl(Vec2U* renderCanvasSize)
    : m_renderCanvasSize(renderCanvasSize) {
    resetCursor();
  }

  void setConfig(MobileGamepadConfig config) {
    if (!config.enabled)
      cancelAll();
    m_config = config;
  }

  void setBindings(std::vector<MobileGamepadBinding> bindings) {
    cancelAll();
    m_bindings = std::move(bindings);
  }

  void beginFrame() {
    m_generatedEvents.clear();
    if (!m_config.enabled)
      cancelAll();
  }

  void endFrame() {
    if (!m_config.enabled)
      return;

    if (m_actionWheelActive) {
      clearStickMovement("gamepad:leftStick");
      clearStickMovement("gamepad:rightStick");
      emitEvent(ActionWheelEvent{false, false, false, actionWheelDirection(), m_actionWheelType});
    } else {
      updateStickMovement("gamepad:leftStick", m_config.leftStick, m_leftStick);
      updateStickMovement("gamepad:rightStick", m_config.rightStick, m_rightStick);
      updateStickAim();
    }
    releaseExpiredPulsedActions();
    processMacroEvents();
    repeatButtons();
  }

  void appendGeneratedEvents(List<InputEvent>& outEvents) {
    outEvents.appendAll(m_generatedEvents);
    m_generatedEvents.clear();
  }

  bool processInputEvent(InputEvent const& event, List<InputEvent>& passthroughEvents) {
    if (!m_config.enabled) {
      passthroughEvents.append(event);
      return false;
    }

    if (auto axis = event.ptr<ControllerAxisEvent>()) {
      ControllerAxisEvent filtered = *axis;
      filtered.controllerAxisValue = applyAxisDeadzone(axis->controllerAxis, axis->controllerAxisValue);
      updateAxisState(filtered.controllerAxis, filtered.controllerAxisValue);

      if (axis->controllerAxis == ControllerAxis::LeftX || axis->controllerAxis == ControllerAxis::LeftY
          || axis->controllerAxis == ControllerAxis::RightX || axis->controllerAxis == ControllerAxis::RightY)
        return true;

      if (axis->controllerAxis == ControllerAxis::TriggerLeft) {
        updateVirtualButton(ControllerButton::TriggerLeft, filtered.controllerAxisValue >= std::clamp(m_config.triggerThreshold, 0.05f, 0.95f));
        return true;
      }

      if (axis->controllerAxis == ControllerAxis::TriggerRight) {
        updateVirtualButton(ControllerButton::TriggerRight, filtered.controllerAxisValue >= std::clamp(m_config.triggerThreshold, 0.05f, 0.95f));
        return true;
      }

      return true;
    }

    if (auto button = event.ptr<ControllerButtonDownEvent>()) {
      pressButton(button->controllerButton);
      return true;
    }

    if (auto button = event.ptr<ControllerButtonUpEvent>()) {
      releaseButton(button->controllerButton);
      return true;
    }

    passthroughEvents.append(event);
    return false;
  }

  void cancelAll() {
    clearPulsedActions();
    closeActionWheel(false);
    m_macroEvents.clear();

    for (auto const& pair : m_keyHoldCounts.pairs()) {
      if (pair.second > 0)
        emitEvent(KeyUpEvent{pair.first});
    }
    for (auto const& pair : m_mouseHoldCounts.pairs()) {
      if (pair.second > 0)
        emitEvent(MouseButtonUpEvent{pair.first, m_cursorPosition});
    }

    m_heldButtons.clear();
    m_toggledButtons.clear();
    m_nextButtonRepeatMs.clear();
    m_keyActionOwners.clear();
    m_keyHoldCounts.clear();
    m_mouseActionOwners.clear();
    m_mouseHoldCounts.clear();
    m_leftStick = {};
    m_rightStick = {};
  }

private:
  struct ActiveButton {
    MobileTouchAction action;
    MobileTouchPressMode pressMode = MobileTouchPressMode::SinglePress;
  };

  Vec2F canvasSize() const {
    if (m_renderCanvasSize && (*m_renderCanvasSize)[0] > 0 && (*m_renderCanvasSize)[1] > 0)
      return Vec2F(*m_renderCanvasSize);
    return {1280.0f, 720.0f};
  }

  void resetCursor() {
    Vec2F canvas = canvasSize();
    m_cursorPosition = {canvas[0] * 0.5f, canvas[1] * 0.5f};
    m_lastAimFrameMs = Time::monotonicMilliseconds();
  }

  float applyAxisDeadzone(ControllerAxis axis, float value) const {
    MobileGamepadStickConfig stick;
    bool useStick = true;
    if (axis == ControllerAxis::LeftX || axis == ControllerAxis::LeftY)
      stick = m_config.leftStick;
    else if (axis == ControllerAxis::RightX || axis == ControllerAxis::RightY)
      stick = m_config.rightStick;
    else
      useStick = false;

    if (!useStick)
      return std::clamp(value, 0.0f, 1.0f);

    float deadzone = std::clamp(stick.deadzone, 0.0f, 0.85f);
    if (std::abs(value) < deadzone)
      return 0.0f;

    float scaled = (std::abs(value) - deadzone) / std::max(0.001f, 1.0f - deadzone);
    scaled = std::copysign(std::clamp(scaled, 0.0f, 1.0f), value);
    if (axis == ControllerAxis::RightY)
      scaled = -scaled;
    if ((axis == ControllerAxis::LeftX || axis == ControllerAxis::RightX) && stick.invertX)
      scaled = -scaled;
    if ((axis == ControllerAxis::LeftY || axis == ControllerAxis::RightY) && stick.invertY)
      scaled = -scaled;
    return scaled;
  }

  void updateAxisState(ControllerAxis axis, float value) {
    if (axis == ControllerAxis::LeftX)
      m_leftStick[0] = value;
    else if (axis == ControllerAxis::LeftY)
      m_leftStick[1] = value;
    else if (axis == ControllerAxis::RightX)
      m_rightStick[0] = value;
    else if (axis == ControllerAxis::RightY)
      m_rightStick[1] = value;
  }

  MobileGamepadBinding const* bindingForButton(ControllerButton button) const {
    for (auto const& binding : m_bindings) {
      if (binding.button == button)
        return &binding;
    }
    return nullptr;
  }

  String buttonOwner(ControllerButton button) const {
    return String("gamepad:") + ControllerButtonNames.getRight(button);
  }

  void updateVirtualButton(ControllerButton button, bool desired) {
    if (desired)
      pressButton(button);
    else
      releaseButton(button);
  }

  void pressButton(ControllerButton button) {
    if (button == ControllerButton::Invalid || m_heldButtons.contains(buttonOwner(button)))
      return;
    auto binding = bindingForButton(button);
    if (!binding || !binding->enabled)
      return;

    String owner = buttonOwner(button);
    m_heldButtons.add(owner);
    ActiveButton active{binding->action, binding->pressMode};
    m_activeButtons[owner] = active;

    if (binding->action.kind == MobileTouchActionKind::GamepadAimModeToggle) {
      startPulsedAction(binding->action, owner);
      return;
    }

    if (binding->action.kind == MobileTouchActionKind::ActionWheel || binding->action.kind == MobileTouchActionKind::InventoryWheel) {
      openActionWheel(owner, binding->action.kind == MobileTouchActionKind::InventoryWheel ? ActionWheelType::Inventory : ActionWheelType::Actions);
      return;
    }

    if (binding->pressMode == MobileTouchPressMode::Toggle) {
      if (m_toggledButtons.contains(owner)) {
        m_toggledButtons.remove(owner);
        setAction(binding->action, owner, false);
      } else {
        m_toggledButtons.add(owner);
        setAction(binding->action, owner, true);
      }
    } else if (binding->pressMode == MobileTouchPressMode::Hold) {
      setAction(binding->action, owner, true);
    } else {
      startPulsedAction(binding->action, owner);
      if (binding->pressMode == MobileTouchPressMode::Repeat)
        m_nextButtonRepeatMs[owner] = Time::monotonicMilliseconds() + 120;
    }
  }

  void releaseButton(ControllerButton button) {
    String owner = buttonOwner(button);
    if (!m_heldButtons.contains(owner))
      return;

    m_heldButtons.remove(owner);
    if (auto active = m_activeButtons.ptr(owner)) {
      if (active->action.kind == MobileTouchActionKind::ActionWheel || active->action.kind == MobileTouchActionKind::InventoryWheel)
        closeActionWheel(true);
      else if (active->pressMode == MobileTouchPressMode::Hold)
        setAction(active->action, owner, false);
      else if (active->pressMode == MobileTouchPressMode::Repeat) {
        m_nextButtonRepeatMs.remove(owner);
        cancelPulsedAction(owner);
      }
    }
    m_activeButtons.remove(owner);
  }

  void repeatButtons() {
    int64_t now = Time::monotonicMilliseconds();
    for (auto const& owner : m_heldButtons.values()) {
      auto active = m_activeButtons.ptr(owner);
      if (!active || active->pressMode != MobileTouchPressMode::Repeat)
        continue;
      auto next = m_nextButtonRepeatMs.value(owner, 0);
      if (next > now)
        continue;
      startPulsedAction(active->action, owner);
      m_nextButtonRepeatMs[owner] = now + 120;
    }
  }

  void clearStickMovement(String const& owner) {
    setKeyOwner(owner + ":right", Key::D, false);
    setKeyOwner(owner + ":left", Key::A, false);
    setKeyOwner(owner + ":up", Key::W, false);
    setKeyOwner(owner + ":down", Key::S, false);
  }

  void updateStickMovement(String const& owner, MobileGamepadStickConfig const& stick, Vec2F const& value) {
    if (!stick.enabled || stick.mode != MobileGamepadStickMode::Movement) {
      clearStickMovement(owner);
      return;
    }

    setKeyOwner(owner + ":right", Key::D, value[0] > 0.30f);
    setKeyOwner(owner + ":left", Key::A, value[0] < -0.30f);
    setKeyOwner(owner + ":up", Key::W, value[1] < -0.30f);
    setKeyOwner(owner + ":down", Key::S, value[1] > 0.30f);
  }

  MobileGamepadStickConfig* activeAimStick(Vec2F& value) {
    if (m_config.rightStick.enabled && m_config.rightStick.mode == MobileGamepadStickMode::Aim && m_rightStick.magnitudeSquared() > 0.0001f) {
      value = m_rightStick;
      return &m_config.rightStick;
    }
    if (m_config.leftStick.enabled && m_config.leftStick.mode == MobileGamepadStickMode::Aim && m_leftStick.magnitudeSquared() > 0.0001f) {
      value = m_leftStick;
      return &m_config.leftStick;
    }
    return nullptr;
  }

  MobileGamepadStickConfig* aimModeToggleStick() {
    if (m_config.rightStick.mode == MobileGamepadStickMode::Aim)
      return &m_config.rightStick;
    if (m_config.leftStick.mode == MobileGamepadStickMode::Aim)
      return &m_config.leftStick;
    return &m_config.rightStick;
  }

  void updateStickAim() {
    Vec2F stickValue;
    auto stick = activeAimStick(stickValue);
    if (!stick) {
      m_lastAimFrameMs = Time::monotonicMilliseconds();
      return;
    }

    Vec2F canvas = canvasSize();
    int64_t now = Time::monotonicMilliseconds();
    float dt = std::clamp((float)(now - m_lastAimFrameMs) / 1000.0f, 0.0f, 0.05f);
    m_lastAimFrameMs = now;

    Vec2F aim{stickValue[0], stickValue[1]};
    if (stick->preciseAim) {
      float shortSide = std::max(1.0f, std::min(canvas[0], canvas[1]));
      float speed = shortSide * 1.35f * std::clamp(stick->sensitivity, 0.10f, 5.0f);
      m_cursorPosition += aim * speed * dt;
      m_cursorPosition[0] = std::clamp(m_cursorPosition[0], 0.0f, canvas[0]);
      m_cursorPosition[1] = std::clamp(m_cursorPosition[1], 0.0f, canvas[1]);
      emitEvent(MouseMoveEvent{{0.0f, 0.0f}, m_cursorPosition, m_config.joystickAimCursorEnabled});
    } else {
      Vec2F center{canvas[0] * 0.5f, canvas[1] * 0.5f};
      float radius = std::min(canvas[0], canvas[1]) * 0.34f * std::clamp(stick->sensitivity, 0.25f, 2.5f);
      m_cursorPosition = center + aim * radius;
      m_cursorPosition[0] = std::clamp(m_cursorPosition[0], 0.0f, canvas[0]);
      m_cursorPosition[1] = std::clamp(m_cursorPosition[1], 0.0f, canvas[1]);
      emitEvent(DirectionalAimEvent{aim, radius, m_config.joystickAimCursorEnabled});
    }
  }

  void setKeyOwner(String const& owner, Key key, bool desired) {
    String token = owner + ":" + KeyNames.getRight(key);
    if (desired && !m_keyActionOwners.contains(token)) {
      m_keyActionOwners.add(token);
      unsigned count = m_keyHoldCounts.value(key, 0);
      m_keyHoldCounts.set(key, count + 1);
      if (count == 0)
        emitEvent(KeyDownEvent{key, noMods()});
    } else if (!desired && m_keyActionOwners.contains(token)) {
      m_keyActionOwners.remove(token);
      unsigned count = m_keyHoldCounts.value(key, 0);
      if (count <= 1) {
        m_keyHoldCounts.remove(key);
        emitEvent(KeyUpEvent{key});
      } else {
        m_keyHoldCounts.set(key, count - 1);
      }
    }
  }

  void setMouseOwner(String const& owner, MouseButton button, bool desired) {
    String token = owner + ":" + MouseButtonNames.getRight(button);
    if (desired && !m_mouseActionOwners.contains(token)) {
      m_mouseActionOwners.add(token);
      unsigned count = m_mouseHoldCounts.value(button, 0);
      m_mouseHoldCounts.set(button, count + 1);
      if (count == 0)
        updateStickAim();
      if (count == 0)
        emitEvent(MouseButtonDownEvent{button, m_cursorPosition});
    } else if (!desired && m_mouseActionOwners.contains(token)) {
      m_mouseActionOwners.remove(token);
      unsigned count = m_mouseHoldCounts.value(button, 0);
      if (count <= 1) {
        m_mouseHoldCounts.remove(button);
        updateStickAim();
        emitEvent(MouseButtonUpEvent{button, m_cursorPosition});
      } else {
        m_mouseHoldCounts.set(button, count - 1);
      }
    }
  }

  void setAction(MobileTouchAction const& action, String const& owner, bool desired) {
    if (action.kind == MobileTouchActionKind::Key) {
      setKeyOwner(owner, action.key, desired);
    } else if (action.kind == MobileTouchActionKind::KeyMacro) {
      if (action.macroSequential) {
        if (desired && !action.keys.empty() && !hasActiveMacro(owner))
          enqueueMacro(action.keys, owner);
      } else {
        for (auto key : action.keys)
          setKeyOwner(owner, key, desired);
      }
    } else if (action.kind == MobileTouchActionKind::MouseButton) {
      setMouseOwner(owner, action.mouseButton, desired);
    } else if (desired && action.kind == MobileTouchActionKind::MouseWheelUp) {
      emitEvent(MouseWheelEvent{MouseWheel::Up, m_cursorPosition});
    } else if (desired && action.kind == MobileTouchActionKind::MouseWheelDown) {
      emitEvent(MouseWheelEvent{MouseWheel::Down, m_cursorPosition});
    } else if (desired && action.kind == MobileTouchActionKind::GamepadAimModeToggle) {
      auto stick = aimModeToggleStick();
      stick->preciseAim = !stick->preciseAim;
    } else if (action.kind == MobileTouchActionKind::ActionWheel || action.kind == MobileTouchActionKind::InventoryWheel) {
      if (desired)
        openActionWheel(owner, action.kind == MobileTouchActionKind::InventoryWheel ? ActionWheelType::Inventory : ActionWheelType::Actions);
      else
        closeActionWheel(true);
    } else if (desired && action.kind == MobileTouchActionKind::UiNavigation) {
      emitEvent(UiNavigationEvent{action.uiNavigationDirection});
    }
  }

  bool actionNeedsRelease(MobileTouchAction const& action) const {
    if (action.kind == MobileTouchActionKind::KeyMacro)
      return !action.macroSequential;
    return action.kind == MobileTouchActionKind::Key || action.kind == MobileTouchActionKind::MouseButton;
  }

  // Sequential macro playback (mirrors the touch adapter). See that adapter for
  // the design notes on timing and per-key owner tokens.
  static constexpr int64_t MacroKeyHoldMs = 45;
  static constexpr int64_t MacroKeyGapMs = 55;

  bool hasActiveMacro(String const& owner) const {
    String prefix = owner + "#macro";
    for (auto const& event : m_macroEvents) {
      if (event.ownerToken.beginsWith(prefix))
        return true;
    }
    return false;
  }

  void enqueueMacro(List<Key> const& keys, String const& owner) {
    int64_t instance = ++m_macroInstanceCounter;
    int64_t cursor = Time::monotonicMilliseconds();
    size_t step = 0;
    for (auto key : keys) {
      String token = strf("{}#macro{}#{}", owner, instance, step);
      m_macroEvents.append(MacroKeyEvent{key, true, cursor, token});
      m_macroEvents.append(MacroKeyEvent{key, false, cursor + MacroKeyHoldMs, token});
      cursor += MacroKeyHoldMs + MacroKeyGapMs;
      ++step;
    }
  }

  void processMacroEvents() {
    if (m_macroEvents.empty())
      return;

    int64_t now = Time::monotonicMilliseconds();
    List<MacroKeyEvent> pending;
    for (auto const& event : m_macroEvents) {
      if (event.atMs <= now)
        setKeyOwner(event.ownerToken, event.key, event.down);
      else
        pending.append(event);
    }
    m_macroEvents = std::move(pending);
  }

  void startPulsedAction(MobileTouchAction const& action, String const& owner) {
    setAction(action, owner, true);
    if (!actionNeedsRelease(action))
      return;
    m_pulsedActions[owner] = action;
    m_pulsedActionReleaseMs[owner] = Time::monotonicMilliseconds() + 55;
  }

  void cancelPulsedAction(String const& owner) {
    if (auto action = m_pulsedActions.ptr(owner))
      setAction(*action, owner, false);
    m_pulsedActions.remove(owner);
    m_pulsedActionReleaseMs.remove(owner);
  }

  void releaseExpiredPulsedActions() {
    int64_t now = Time::monotonicMilliseconds();
    StringList expired;
    for (auto const& pair : m_pulsedActionReleaseMs.pairs()) {
      if (pair.second <= now)
        expired.append(pair.first);
    }
    for (auto const& owner : expired)
      cancelPulsedAction(owner);
  }

  void clearPulsedActions() {
    StringList owners;
    for (auto const& pair : m_pulsedActions.pairs())
      owners.append(pair.first);
    for (auto const& owner : owners)
      cancelPulsedAction(owner);
  }

  Vec2F actionWheelDirection() const {
    if (m_rightStick.magnitudeSquared() >= m_leftStick.magnitudeSquared())
      return {m_rightStick[0], -m_rightStick[1]};
    return m_leftStick;
  }

  void openActionWheel(String const& owner, ActionWheelType type) {
    if (m_actionWheelActive)
      return;
    m_actionWheelActive = true;
    m_actionWheelOwner = owner;
    m_actionWheelType = type;
    emitEvent(ActionWheelEvent{true, false, false, actionWheelDirection(), m_actionWheelType});
  }

  void closeActionWheel(bool confirm) {
    if (!m_actionWheelActive)
      return;
    emitEvent(ActionWheelEvent{false, confirm, !confirm, actionWheelDirection(), m_actionWheelType});
    m_actionWheelActive = false;
    m_actionWheelOwner = {};
    m_actionWheelType = ActionWheelType::Actions;
  }

  void emitEvent(InputEvent const& event) {
    m_generatedEvents.append(event);
  }

  Vec2U* m_renderCanvasSize = nullptr;
  MobileGamepadConfig m_config;
  std::vector<MobileGamepadBinding> m_bindings = defaultGamepadBindings();
  List<InputEvent> m_generatedEvents;
  Vec2F m_leftStick;
  Vec2F m_rightStick;
  Vec2F m_cursorPosition;
  int64_t m_lastAimFrameMs = 0;
  StringSet m_heldButtons;
  StringSet m_toggledButtons;
  bool m_actionWheelActive = false;
  String m_actionWheelOwner;
  ActionWheelType m_actionWheelType = ActionWheelType::Actions;
  StringMap<ActiveButton> m_activeButtons;
  StringMap<int64_t> m_nextButtonRepeatMs;
  StringMap<MobileTouchAction> m_pulsedActions;
  StringMap<int64_t> m_pulsedActionReleaseMs;
  StringSet m_keyActionOwners;
  HashMap<Key, unsigned> m_keyHoldCounts;
  StringSet m_mouseActionOwners;
  HashMap<MouseButton, unsigned> m_mouseHoldCounts;

  struct MacroKeyEvent {
    Key key;
    bool down;
    int64_t atMs;
    String ownerToken;
  };
  List<MacroKeyEvent> m_macroEvents;
  int64_t m_macroInstanceCounter = 0;
};



MobileTouchInputAdapter::MobileTouchInputAdapter(Vec2U* windowSize, Vec2U* renderCanvasSize, float* displayScale, SafeAreaInsets* safeArea)
  : m_impl(make_unique<Impl>(windowSize, renderCanvasSize, displayScale, safeArea)) {}

MobileTouchInputAdapter::~MobileTouchInputAdapter() = default;

void MobileTouchInputAdapter::setConfig(MobileTouchConfig config) { m_impl->setConfig(std::move(config)); }
void MobileTouchInputAdapter::setHudVisibilityHandler(std::function<void(bool)> handler) { m_impl->setHudVisibilityHandler(std::move(handler)); }
void MobileTouchInputAdapter::setPauseToggleHandler(std::function<void()> handler) { m_impl->setPauseToggleHandler(std::move(handler)); }
void MobileTouchInputAdapter::setManipulatorWheelHandler(std::function<void(bool, bool, bool, Vec2F const&, Vec2F const&)> handler) { m_impl->setManipulatorWheelHandler(std::move(handler)); }
void MobileTouchInputAdapter::setHapticHandler(std::function<void(int, int)> handler) { m_impl->setHapticHandler(std::move(handler)); }
void MobileTouchInputAdapter::snapCursorToGamePos(Vec2F const& gameCanvasPos) { m_impl->snapCursorToGamePos(gameCanvasPos); }
void MobileTouchInputAdapter::setTextureLoader(std::function<uintptr_t(String const&)> loader) { m_impl->setTextureLoader(std::move(loader)); }
void MobileTouchInputAdapter::setFacingLeft(bool left) { m_impl->setFacingLeft(left); }
void MobileTouchInputAdapter::setHotbarGroup(unsigned group) { m_impl->setHotbarGroup(group); }
void MobileTouchInputAdapter::setHotbarSlot(int slot) { m_impl->setHotbarSlot(slot); }
void MobileTouchInputAdapter::setCombatState(MobileCombatState const& state) { m_impl->setCombatState(state); }
void MobileTouchInputAdapter::setHudHitTest(std::function<bool(Vec2F const&)> test) { m_impl->setHudHitTest(std::move(test)); }
void MobileTouchInputAdapter::setUiScrollHitTest(std::function<bool(Vec2F const&)> test) { m_impl->setUiScrollHitTest(std::move(test)); }
void MobileTouchInputAdapter::setInteractTapHandler(std::function<bool(Vec2F const&)> handler) { m_impl->setInteractTapHandler(std::move(handler)); }
void MobileTouchInputAdapter::setInterfaceObstructed(bool obstructed) { m_impl->setInterfaceObstructed(obstructed); }
void MobileTouchInputAdapter::setGyroAvailable(bool available) { m_impl->setGyroAvailable(available); }
void MobileTouchInputAdapter::setElements(std::vector<MobileTouchElement> elements) { m_impl->setElements(std::move(elements)); }
void MobileTouchInputAdapter::beginFrame() { m_impl->beginFrame(); }
void MobileTouchInputAdapter::endFrame() { m_impl->endFrame(); }
void MobileTouchInputAdapter::appendGeneratedEvents(List<InputEvent>& outEvents) { m_impl->appendGeneratedEvents(outEvents); }
bool MobileTouchInputAdapter::gyroSensorRequested() const { return m_impl->gyroSensorRequested(); }
bool MobileTouchInputAdapter::autoAimRuntimeActive() const { return m_impl->autoAimRuntimeActive(); }
void MobileTouchInputAdapter::setGyroInput(std::array<float, 3> const& data, bool hasData, SDL_DisplayOrientation orientation) { m_impl->setGyroInput(data, hasData, orientation); }
bool MobileTouchInputAdapter::processSdlEvent(SDL_Event const& event) { return m_impl->processSdlEvent(event); }
void MobileTouchInputAdapter::cancelAll() { m_impl->cancelAll(); }
void MobileTouchInputAdapter::drawOverlay(float fps) { m_impl->drawOverlay(fps); }
void MobileTouchInputAdapter::setGameplayActive(bool active) { m_impl->setGameplayActive(active); }
bool MobileTouchInputAdapter::overlayEnabled() const { return m_impl->overlayEnabled(); }

MobileGamepadInputAdapter::MobileGamepadInputAdapter(Vec2U* renderCanvasSize)
  : m_impl(make_unique<Impl>(renderCanvasSize)) {}

MobileGamepadInputAdapter::~MobileGamepadInputAdapter() = default;

void MobileGamepadInputAdapter::setConfig(MobileGamepadConfig config) { m_impl->setConfig(std::move(config)); }
void MobileGamepadInputAdapter::setBindings(std::vector<MobileGamepadBinding> bindings) { m_impl->setBindings(std::move(bindings)); }
void MobileGamepadInputAdapter::beginFrame() { m_impl->beginFrame(); }
void MobileGamepadInputAdapter::endFrame() { m_impl->endFrame(); }
void MobileGamepadInputAdapter::appendGeneratedEvents(List<InputEvent>& outEvents) { m_impl->appendGeneratedEvents(outEvents); }
bool MobileGamepadInputAdapter::processInputEvent(InputEvent const& event, List<InputEvent>& passthroughEvents) { return m_impl->processInputEvent(event, passthroughEvents); }
void MobileGamepadInputAdapter::cancelAll() { m_impl->cancelAll(); }


}
