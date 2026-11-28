#include "gtest/gtest.h"
#include "StarFile.hpp"
#include <algorithm>
#include <chrono>
#include <thread>
#include "mobile/StarMobileControls.hpp"
// Isolate input mapping from the launcher's localisation and host services.
namespace Star {
String launcherTextStatic(String const&, String const& fallback) { return fallback; }
KeyMod noMods() { return KeyMod::NoMod; }
}
using namespace Star;

TEST(MobileControls, MenusReleaseHeldKeysAndUsePointerInputWithoutOverlay) {
  Vec2U size{1000, 500};
  MobileTouchInputAdapter adapter(&size);
  MobileTouchConfig config;
  config.enabled = true;
  config.directTouchGestures = false;
  adapter.setConfig(config);
  MobileTouchElement button;
  button.id = "test-button";
  button.position = {0.5f, 0.5f};
  button.action.kind = MobileTouchActionKind::Key;
  button.action.key = Key::W;
  adapter.setElements({button});
  SDL_Event down{};
  down.type = SDL_EVENT_FINGER_DOWN;
  down.tfinger.fingerID = 1;
  down.tfinger.x = 0.5f; down.tfinger.y = 0.5f;
  adapter.beginFrame();
  ASSERT_TRUE(adapter.processSdlEvent(down));
  adapter.endFrame();
  List<InputEvent> events;
  adapter.appendGeneratedEvents(events);
  ASSERT_TRUE(events.any([](auto const& e) { return e.template is<KeyDownEvent>(); }));

  adapter.beginFrame();
  adapter.setGameplayActive(false);
  adapter.appendGeneratedEvents(events);
  EXPECT_FALSE(adapter.overlayEnabled());
  EXPECT_TRUE(adapter.processSdlEvent(down));
  EXPECT_TRUE(events.any([](auto const& e) { return e.template is<KeyUpEvent>(); }));
  adapter.setGameplayActive(true);
  EXPECT_TRUE(adapter.overlayEnabled());
}

TEST(MobileControls, MenuTapsIgnoreGameplaySettingsAndKeepScaledReleasePosition) {
  for (bool revamped : {true, false}) {
    for (bool enabled : {true, false}) {
      Vec2U size{2200, 1200};
      Vec2U renderSize{1000, 500};
      SafeAreaInsets safeArea{100, 100, 100, 100};
      MobileTouchInputAdapter adapter(&size, &renderSize, nullptr, &safeArea);
      MobileTouchConfig config;
      config.revamped = revamped;
      config.enabled = enabled;
      config.directTouchGestures = enabled;
      config.directTouchGestureMode = DirectTouchGestureMode::Touchpad;
      config.directTouchSingleAction = keyAction(Key::W);
      adapter.setConfig(config);
      adapter.setGameplayActive(false);
      MobileTouchElement button;
      button.id = "hidden-button";
      button.position = {0.5f, 0.5f};
      button.action = keyAction(Key::Space);
      adapter.setElements({button});
      EXPECT_FALSE(adapter.overlayEnabled());

      auto finger = [&](SDL_EventType type, float x) {
        adapter.beginFrame();
        SDL_Event event{};
        event.type = type;
        event.tfinger.fingerID = 1;
        event.tfinger.x = x;
        event.tfinger.y = 0.5f;
        EXPECT_TRUE(adapter.processSdlEvent(event));
        adapter.endFrame();
        List<InputEvent> events;
        adapter.appendGeneratedEvents(events);
        return events;
      };
      auto events = finger(SDL_EVENT_FINGER_DOWN, 0.5f);
      ASSERT_EQ(2u, events.size());
      EXPECT_EQ(Vec2F(500, 250), events[0].get<MouseMoveEvent>().mousePosition);
      auto down = events[1].get<MouseButtonDownEvent>();
      EXPECT_EQ(MouseButton::Left, down.mouseButton);
      EXPECT_EQ(Vec2F(500, 250), down.mousePosition);

      events = finger(SDL_EVENT_FINGER_MOTION, 0.75f);
      ASSERT_EQ(1u, events.size());
      EXPECT_EQ(Vec2F(775, 250), events[0].get<MouseMoveEvent>().mousePosition);
      events = finger(SDL_EVENT_FINGER_UP, 0.75f);
      ASSERT_EQ(2u, events.size());
      EXPECT_EQ(Vec2F(775, 250), events[0].get<MouseMoveEvent>().mousePosition);
      auto up = events[1].get<MouseButtonUpEvent>();
      EXPECT_EQ(MouseButton::Left, up.mouseButton);
      EXPECT_EQ(Vec2F(775, 250), up.mousePosition);

      adapter.beginFrame();
      adapter.endFrame();
      events.clear();
      adapter.appendGeneratedEvents(events);
      EXPECT_TRUE(events.empty());
    }
  }
}

TEST(MobileControls, GameplayDoesNotOverrideDisabledTouchPreference) {
  Vec2U size{1000, 500};
  MobileTouchInputAdapter adapter(&size);
  MobileTouchConfig config;
  config.enabled = false;
  adapter.setConfig(config);
  adapter.setGameplayActive(false);
  adapter.setGameplayActive(true);
  EXPECT_FALSE(adapter.overlayEnabled());
  SDL_Event event{};
  event.type = SDL_EVENT_FINGER_DOWN;
  EXPECT_FALSE(adapter.processSdlEvent(event));
}

TEST(MobileControls, MenuPointerReleasesOnCancelAndGameplayTransition) {
  for (bool enterGameplay : {true, false}) {
    Vec2U size{1000, 500};
    MobileTouchInputAdapter adapter(&size);
    adapter.setGameplayActive(false);
    SDL_Event event{};
    event.type = SDL_EVENT_FINGER_DOWN;
    event.tfinger.fingerID = 1;
    event.tfinger.x = event.tfinger.y = 0.5f;
    adapter.beginFrame();
    ASSERT_TRUE(adapter.processSdlEvent(event));
    List<InputEvent> events;
    adapter.appendGeneratedEvents(events);
    adapter.beginFrame();
    if (enterGameplay)
      adapter.setGameplayActive(true);
    else
      adapter.cancelAll();
    events.clear();
    adapter.appendGeneratedEvents(events);
    ASSERT_EQ(1u, events.size());
    EXPECT_EQ(MouseButton::Left, events[0].get<MouseButtonUpEvent>().mouseButton);
    adapter.beginFrame();
    event.type = SDL_EVENT_FINGER_UP;
    adapter.processSdlEvent(event);
    events.clear();
    adapter.appendGeneratedEvents(events);
    EXPECT_TRUE(events.empty());
    EXPECT_EQ(enterGameplay, adapter.overlayEnabled());
  }
}

TEST(MobileControls, MouseSynthesizedFingersDoNotDuplicatePointerInput) {
  Vec2U size{1000, 500};
  MobileTouchInputAdapter adapter(&size);
  adapter.setGameplayActive(false);
  SDL_Event event{};
  event.type = SDL_EVENT_FINGER_DOWN;
  event.tfinger.touchID = SDL_MOUSE_TOUCHID;
  event.tfinger.fingerID = 1;
  event.tfinger.x = event.tfinger.y = 0.5f;
  adapter.beginFrame();
  EXPECT_FALSE(adapter.processSdlEvent(event));
  List<InputEvent> events;
  adapter.appendGeneratedEvents(events);
  EXPECT_TRUE(events.empty());
}

TEST(MobileControls, TouchpadCanAimWhileAnotherFingerHoldsAttack) {
  Vec2U size{1000, 500};
  MobileTouchInputAdapter adapter(&size);
  MobileTouchConfig config;
  config.directTouchGestures = true;
  config.directTouchGestureMode = DirectTouchGestureMode::Touchpad;
  config.directTouchSingleAction = noneAction();
  config.directTouchTwoFingerAction = noneAction();
  adapter.setConfig(config);
  MobileTouchElement attack;
  attack.id = "attack";
  attack.kind = MobileTouchElementKind::Button;
  attack.position = {0.2f, 0.5f};
  attack.action = mouseAction(MouseButton::Left);
  adapter.setElements({attack});

  auto finger = [&](SDL_EventType type, SDL_FingerID id, float x) {
    SDL_Event event{};
    event.type = type;
    event.tfinger.fingerID = id;
    event.tfinger.x = x;
    event.tfinger.y = 0.5f;
    return adapter.processSdlEvent(event);
  };
  auto events = [&]() {
    List<InputEvent> result;
    adapter.appendGeneratedEvents(result);
    return result;
  };
  adapter.beginFrame();
  EXPECT_TRUE(finger(SDL_EVENT_FINGER_DOWN, 1, 0.7f));
  EXPECT_FALSE(events().any([](auto const& e) { return e.template is<MouseButtonDownEvent>(); }));
  EXPECT_TRUE(finger(SDL_EVENT_FINGER_DOWN, 2, 0.2f));
  EXPECT_TRUE(finger(SDL_EVENT_FINGER_MOTION, 1, 0.8f));
  auto held = events();
  EXPECT_TRUE(held.any([](auto const& e) { return e.template is<MouseButtonDownEvent>(); }));
  EXPECT_FALSE(held.any([](auto const& e) { return e.template is<MouseButtonUpEvent>(); }));
  adapter.beginFrame();
  EXPECT_TRUE(finger(SDL_EVENT_FINGER_UP, 2, 0.2f));
  EXPECT_TRUE(events().any([](auto const& e) { return e.template is<MouseButtonUpEvent>(); }));
  EXPECT_TRUE(finger(SDL_EVENT_FINGER_MOTION, 1, 0.9f));
  EXPECT_FALSE(events().any([](auto const& e) { return e.template is<MouseButtonDownEvent>(); }));
  EXPECT_TRUE(finger(SDL_EVENT_FINGER_UP, 1, 0.9f));
}

TEST(MobileControls, CancelReleasesHeldMacroExactlyOnce) {
  Vec2U size{1000, 500};
  MobileTouchInputAdapter adapter(&size);
  MobileTouchConfig config;
  config.directTouchGestures = false;
  adapter.setConfig(config);
  MobileTouchElement button;
  button.id = "macro";
  button.kind = MobileTouchElementKind::Button;
  button.position = {0.5f, 0.5f};
  button.action = macroAction({Key::W, Key::Space}, false);
  adapter.setElements({button});
  SDL_Event event{};
  event.type = SDL_EVENT_FINGER_DOWN;
  event.tfinger.fingerID = 1;
  event.tfinger.x = event.tfinger.y = 0.5f;
  adapter.beginFrame();
  ASSERT_TRUE(adapter.processSdlEvent(event));
  adapter.beginFrame();
  adapter.cancelAll();
  List<InputEvent> released;
  adapter.appendGeneratedEvents(released);
  EXPECT_EQ(2u, released.size());
  EXPECT_TRUE(released.all([](auto const& e) { return e.template is<KeyUpEvent>(); }));
  adapter.beginFrame();
  adapter.cancelAll();
  released.clear();
  adapter.appendGeneratedEvents(released);
  EXPECT_TRUE(released.empty());
}

TEST(MobileControls, RevampedAndLegacyLayoutsKeepIndependentCustomizations) {
  auto legacy = defaultTouchElements(false);
  legacy.front().position = {0.3f, 0.4f};
  auto revamped = defaultTouchElements();
  revamped.front().position = {0.6f, 0.7f};
  Json config = JsonObject{{"touch", JsonObject{
    {"layout", "revamped"}, {"elements", jsonFromTouchElements(legacy)},
    {"revampedElements", jsonFromTouchElements(revamped)}}}};
  auto modern = touchElementsFromConfig(config);
  EXPECT_EQ(revamped.front().position, modern.front().position);
  EXPECT_EQ(revamped.front().sprite, modern.front().sprite);
  config = JsonObject{{"touch", JsonObject{{"layout", "legacy"}, {"elements", jsonFromTouchElements(legacy)}}}};
  EXPECT_EQ(legacy.front().position, touchElementsFromConfig(config).front().position);
  EXPECT_TRUE(touchElementsFromConfig(config).front().sprite.empty());
  // An existing install selects the new default without overwriting old data.
  config = JsonObject{{"touch", JsonObject{{"elements", jsonFromTouchElements(legacy)}}}};
  EXPECT_EQ(defaultTouchElements().front().position, touchElementsFromConfig(config).front().position);
}

namespace {
struct TouchDriver {
  Vec2U size{1000, 500};
  MobileTouchInputAdapter adapter{&size};
  List<InputEvent> finger(SDL_EventType type, int id, float x, float y = 0.5f) {
    adapter.beginFrame();
    SDL_Event e{};
    e.type = type; e.tfinger.fingerID = id; e.tfinger.x = x; e.tfinger.y = y;
    adapter.processSdlEvent(e);
    adapter.endFrame();
    List<InputEvent> result;
    adapter.appendGeneratedEvents(result);
    return result;
  }
};
}

TEST(MobileControls, AimCyclesAllFourModesAndReleasesEachHand) {
  TouchDriver d;
  MobileTouchConfig config;
  config.directTouchGestures = false;
  d.adapter.setConfig(config);
  MobileTouchElement cycle;
  cycle.id = "mode"; cycle.position = {0.2f, 0.5f};
  cycle.action.kind = MobileTouchActionKind::TouchAimModeCycle;
  cycle.pressMode = MobileTouchPressMode::SinglePress;
  MobileTouchElement aim;
  aim.id = "aim"; aim.position = {0.75f, 0.5f}; aim.kind = MobileTouchElementKind::AimJoystick;
  d.adapter.setElements({cycle, aim});
  bool left = false, right = false;
  auto track = [&](List<InputEvent> const& events) {
    for (auto const& e : events) {
      if (auto down = e.ptr<MouseButtonDownEvent>())
        (down->mouseButton == MouseButton::Left ? left : right) = true;
      if (auto up = e.ptr<MouseButtonUpEvent>())
        (up->mouseButton == MouseButton::Left ? left : right) = false;
    }
  };
  track(d.finger(SDL_EVENT_FINGER_DOWN, 1, 0.78f));
  EXPECT_TRUE(left); EXPECT_FALSE(right);
  for (unsigned mode = 1; mode <= 4; ++mode) {
    track(d.finger(SDL_EVENT_FINGER_DOWN, 2, 0.2f));
    track(d.finger(SDL_EVENT_FINGER_UP, 2, 0.2f));
    EXPECT_EQ(mode % 4 == 0 || mode % 4 == 2, left);
    EXPECT_EQ(mode % 4 == 1 || mode % 4 == 2, right);
  }
  track(d.finger(SDL_EVENT_FINGER_CANCELED, 1, 0.78f));
  EXPECT_FALSE(left); EXPECT_FALSE(right);
}

TEST(MobileControls, OpeningWindowsReleasesHiddenControlsAndUsesPointerInput) {
  TouchDriver d;
  MobileTouchConfig config;
  config.directTouchGestures = false;
  d.adapter.setConfig(config);
  MobileTouchElement attack;
  attack.id = "attack"; attack.position = {0.8f, 0.5f};
  attack.action = mouseAction(MouseButton::Right);
  attack.hideWhenWindowsOpen = true;
  d.adapter.setElements({attack});
  auto events = d.finger(SDL_EVENT_FINGER_DOWN, 1, 0.8f);
  ASSERT_TRUE(events.any([](auto const& e) { return e.template is<MouseButtonDownEvent>(); }));
  d.adapter.beginFrame();
  d.adapter.setInterfaceObstructed(true);
  d.adapter.appendGeneratedEvents(events);
  EXPECT_TRUE(events.any([](auto const& e) { return e.template is<MouseButtonUpEvent>(); }));
  events = d.finger(SDL_EVENT_FINGER_DOWN, 2, 0.8f);
  ASSERT_FALSE(events.empty());
  for (auto const& e : events)
    if (auto down = e.template ptr<MouseButtonDownEvent>())
      EXPECT_EQ(MouseButton::Left, down->mouseButton);
  d.adapter.beginFrame();
  d.adapter.setInterfaceObstructed(false);
  events.clear();
  d.adapter.appendGeneratedEvents(events);
  EXPECT_TRUE(events.any([](auto const& e) { return e.template is<MouseButtonUpEvent>(); }));
}

TEST(MobileControls, LegacyAimStickDoesNotAutoAttack) {
  TouchDriver d;
  MobileTouchConfig config;
  config.revamped = false;
  config.directTouchGestures = false;
  d.adapter.setConfig(config);
  MobileTouchElement aim;
  aim.id = "aim"; aim.position = {0.75f, 0.5f}; aim.kind = MobileTouchElementKind::AimJoystick;
  d.adapter.setElements({aim});
  auto events = d.finger(SDL_EVENT_FINGER_DOWN, 1, 0.78f);
  EXPECT_FALSE(events.any([](auto const& e) { return e.template is<MouseButtonDownEvent>(); }));
}

TEST(MobileControls, WalkToggleDoesNotShiftClickInventoryAndResumesAfterwards) {
  TouchDriver d;
  MobileTouchElement walk;
  walk.id = "walk"; walk.position = {0.2f, 0.5f};
  walk.action = keyAction(Key::LShift); walk.pressMode = MobileTouchPressMode::Toggle;
  d.adapter.setElements({walk});
  auto events = d.finger(SDL_EVENT_FINGER_DOWN, 1, 0.2f);
  EXPECT_TRUE(events.any([](auto const& e) { return e.template is<KeyDownEvent>(); }));
  d.finger(SDL_EVENT_FINGER_UP, 1, 0.2f);
  d.adapter.beginFrame();
  d.adapter.setInterfaceObstructed(true);
  events.clear();
  d.adapter.appendGeneratedEvents(events);
  EXPECT_TRUE(events.any([](auto const& e) { return e.template is<KeyUpEvent>(); }));
  d.adapter.beginFrame();
  d.adapter.setInterfaceObstructed(false);
  events.clear();
  d.adapter.appendGeneratedEvents(events);
  EXPECT_TRUE(events.any([](auto const& e) { return e.template is<KeyDownEvent>(); }));
  events = d.finger(SDL_EVENT_FINGER_DOWN, 1, 0.2f);
  EXPECT_TRUE(events.any([](auto const& e) { return e.template is<KeyUpEvent>(); }));
}

TEST(MobileControls, SpriteButtonCornersTakePriorityOverSticks) {
  TouchDriver d;
  MobileTouchElement stick;
  stick.id = "stick"; stick.position = {0.5f, 0.5f}; stick.kind = MobileTouchElementKind::Joystick;
  MobileTouchElement button;
  button.id = "button"; button.position = {0.5f, 0.5f}; button.action = keyAction(Key::Space);
  d.adapter.setElements({stick, button});
  auto events = d.finger(SDL_EVENT_FINGER_DOWN, 1, 0.522f, 0.544f);
  ASSERT_TRUE(events.any([](auto const& e) {
    auto key = e.template ptr<KeyDownEvent>();
    return key && key->key == Key::Space;
  }));
}

TEST(MobileControls, VisibilityCycleReleasesAttacksAndRetainsRestoreButton) {
  TouchDriver d;
  MobileTouchConfig config;
  config.directTouchGestures = false;
  d.adapter.setConfig(config);
  MobileTouchElement visibility;
  visibility.id = "hide"; visibility.position = {0.2f, 0.5f};
  visibility.action.kind = MobileTouchActionKind::OverlayVisibilityCycle;
  visibility.pressMode = MobileTouchPressMode::SinglePress;
  MobileTouchElement attack;
  attack.id = "attack"; attack.position = {0.8f, 0.5f}; attack.action = mouseAction(MouseButton::Right);
  d.adapter.setElements({visibility, attack});
  d.finger(SDL_EVENT_FINGER_DOWN, 1, 0.8f);
  auto events = d.finger(SDL_EVENT_FINGER_DOWN, 2, 0.2f);
  EXPECT_TRUE(events.any([](auto const& e) { return e.template is<MouseButtonUpEvent>(); }));
  d.finger(SDL_EVENT_FINGER_UP, 2, 0.2f);
  events = d.finger(SDL_EVENT_FINGER_DOWN, 3, 0.8f);
  EXPECT_FALSE(events.any([](auto const& e) { return e.template is<MouseButtonDownEvent>(); }));
  for (unsigned phase = 0; phase < 2; ++phase) {
    events = d.finger(SDL_EVENT_FINGER_DOWN, 2, 0.2f);
    EXPECT_TRUE(events.any([](auto const& e) {
      auto key = e.template ptr<KeyDownEvent>();
      return key && key->key == Key::F1;
    }));
    d.finger(SDL_EVENT_FINGER_UP, 2, 0.2f);
  }
  events = d.finger(SDL_EVENT_FINGER_DOWN, 4, 0.8f);
  EXPECT_TRUE(events.any([](auto const& e) { return e.template is<MouseButtonDownEvent>(); }));
}

TEST(MobileControls, RevampedMovementStickDoesNotFireOnTap) {
  TouchDriver d;
  MobileTouchElement stick;
  stick.id = "stick"; stick.position = {0.5f, 0.5f}; stick.kind = MobileTouchElementKind::Joystick;
  d.adapter.setElements({stick});
  d.finger(SDL_EVENT_FINGER_DOWN, 1, 0.5f);
  auto events = d.finger(SDL_EVENT_FINGER_UP, 1, 0.5f);
  EXPECT_FALSE(events.any([](auto const& e) { return e.template is<MouseButtonDownEvent>(); }));
}

TEST(MobileControls, BundledSpritesExistForAllModesAndPressStates) {
  String assets = File::relativeTo(File::dirName(__FILE__), "../../assets");
  EXPECT_TRUE(File::isFile(File::relativeTo(assets, "osbm/controls/joystick_base.png")));
  for (auto const& element : defaultTouchElements()) {
    for (unsigned mode = 0; mode < 4; ++mode) {
      for (bool held : {false, true}) {
        auto path = touchElementSprite(element, held, mode, mode % 2);
        EXPECT_TRUE(File::isFile(File::relativeTo(assets, path))) << path.utf8Ptr();
      }
    }
  }
}

TEST(MobileControls, BodyTechDoubleTapsWhileMovementStickIsHeld) {
  TouchDriver d;
  MobileTouchElement stick;
  stick.id = "stick"; stick.position = {0.3f, 0.5f}; stick.kind = MobileTouchElementKind::Joystick;
  MobileTouchElement dash;
  dash.id = "dash"; dash.position = {0.8f, 0.5f}; dash.action.kind = MobileTouchActionKind::BodyTech;
  d.adapter.setElements({stick, dash});
  auto events = d.finger(SDL_EVENT_FINGER_DOWN, 1, 0.27f);
  ASSERT_TRUE(events.any([](auto const& e) {
    auto down = e.template ptr<KeyDownEvent>();
    return down && down->key == Key::A;
  }));
  events = d.finger(SDL_EVENT_FINGER_DOWN, 2, 0.8f);
  EXPECT_TRUE(events.any([](auto const& e) { return e.template is<KeyUpEvent>(); }));
  EXPECT_FALSE(events.any([](auto const& e) { return e.template is<KeyDownEvent>(); }));
  unsigned presses = 0;
  auto countPresses = [&](List<InputEvent> const& batch) {
    for (auto const& e : batch)
      if (auto key = e.ptr<KeyDownEvent>()) {
        EXPECT_EQ(Key::A, key->key);
        ++presses;
      }
  };
  countPresses(events);
  for (unsigned i = 0; i < 12; ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(25));
    d.adapter.beginFrame();
    d.adapter.endFrame();
    events.clear();
    d.adapter.appendGeneratedEvents(events);
    countPresses(events);
  }
  // Two taps, followed by restoring the stick's continuous movement.
  EXPECT_GE(presses, 3u);
  d.adapter.cancelAll();
}

TEST(MobileControls, BodyTechUsesFacingDirectionWhenStanding) {
  TouchDriver d;
  d.adapter.setFacingLeft(true);
  MobileTouchElement dash;
  dash.id = "dash"; dash.position = {0.8f, 0.5f}; dash.action.kind = MobileTouchActionKind::BodyTech;
  d.adapter.setElements({dash});
  auto events = d.finger(SDL_EVENT_FINGER_DOWN, 1, 0.8f);
  std::this_thread::sleep_for(std::chrono::milliseconds(65));
  d.adapter.beginFrame();
  d.adapter.endFrame();
  d.adapter.appendGeneratedEvents(events);
  EXPECT_TRUE(events.any([](auto const& e) {
    auto key = e.template ptr<KeyDownEvent>();
    return key && key->key == Key::A;
  }));
}

TEST(MobileControls, HudVisibilityUsesHostActionWithoutDependingOnKeyBindings) {
  TouchDriver d;
  MobileTouchElement visibility;
  visibility.id = "hide"; visibility.position = {0.2f, 0.5f};
  visibility.action.kind = MobileTouchActionKind::OverlayVisibilityCycle;
  d.adapter.setElements({visibility});
  std::vector<bool> requests;
  d.adapter.setHudVisibilityHandler([&](bool visible) { requests.push_back(visible); });
  for (unsigned phase = 0; phase < 3; ++phase) {
    auto events = d.finger(SDL_EVENT_FINGER_DOWN, 1, 0.2f);
    EXPECT_FALSE(events.any([](auto const& e) { return e.template is<KeyDownEvent>(); }));
    d.finger(SDL_EVENT_FINGER_UP, 1, 0.2f);
  }
  ASSERT_EQ(2u, requests.size());
  EXPECT_FALSE(requests[0]);
  EXPECT_TRUE(requests[1]);
}

TEST(MobileControls, BodyTechKeepsTapEdgesOnSeparateSlowFramesAndStopsForWindows) {
  TouchDriver d;
  MobileTouchElement dash;
  dash.id = "dash"; dash.position = {0.8f, 0.5f}; dash.action.kind = MobileTouchActionKind::BodyTech;
  dash.hideWhenWindowsOpen = true;
  d.adapter.setElements({dash});
  d.finger(SDL_EVENT_FINGER_DOWN, 1, 0.8f);
  for (unsigned phase = 0; phase < 4; ++phase) {
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    d.adapter.beginFrame(); d.adapter.endFrame();
    List<InputEvent> events;
    d.adapter.appendGeneratedEvents(events);
    unsigned edges = 0;
    for (auto const& event : events) {
      if (event.is<KeyDownEvent>()) { EXPECT_EQ(0u, phase % 2); ++edges; }
      if (event.is<KeyUpEvent>()) { EXPECT_EQ(1u, phase % 2); ++edges; }
    }
    EXPECT_EQ(1u, edges);
  }
  d.finger(SDL_EVENT_FINGER_UP, 1, 0.8f);
  d.finger(SDL_EVENT_FINGER_DOWN, 1, 0.8f);
  std::this_thread::sleep_for(std::chrono::milliseconds(65));
  d.adapter.beginFrame(); d.adapter.endFrame();
  List<InputEvent> events;
  d.adapter.appendGeneratedEvents(events);
  d.adapter.setInterfaceObstructed(true);
  events.clear(); d.adapter.appendGeneratedEvents(events);
  EXPECT_TRUE(events.any([](auto const& e) { return e.template is<KeyUpEvent>(); }));
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  d.adapter.beginFrame(); d.adapter.endFrame();
  events.clear(); d.adapter.appendGeneratedEvents(events);
  EXPECT_TRUE(events.empty());
}

TEST(MobileControls, TabletLayoutAndPresetsKeepIndependentCustomizations) {
  auto legacy = defaultTouchElements(MobileTouchLayout::Legacy);
  legacy.front().position = {0.3f, 0.4f};
  auto revamped = defaultTouchElements(MobileTouchLayout::Revamped);
  revamped.front().position = {0.6f, 0.7f};
  auto tablet = defaultTouchElements(MobileTouchLayout::Tablet);
  tablet.front().position = {0.11f, 0.22f};

  Json config = JsonObject{{"touch", JsonObject{
    {"layout", "tablet"},
    {"elements", jsonFromTouchElements(legacy)},
    {"revampedElements", jsonFromTouchElements(revamped)},
    {"tabletElements", jsonFromTouchElements(tablet)}
  }}};
  auto loadedTablet = touchElementsFromConfig(config);
  EXPECT_EQ(tablet.front().position, loadedTablet.front().position);
  bool foundDragPrimary = false;
  for (auto const& el : loadedTablet) {
    if (el.id == "aimLeftHand") {
      EXPECT_TRUE(el.dragToAim);
      foundDragPrimary = true;
    }
  }
  EXPECT_TRUE(foundDragPrimary);

  MobileTouchConfig preset;
  applyTabletPresetConfig(preset);
  EXPECT_TRUE(preset.revamped);
  EXPECT_TRUE(preset.tabletMode);
  EXPECT_EQ(DirectTouchGestureMode::Touchpad, preset.directTouchGestureMode);
  EXPECT_TRUE(preset.touchpadRightZoneOnly);
  EXPECT_TRUE(preset.floatingJoysticks);
  EXPECT_TRUE(preset.enhancedAimReticle);
  EXPECT_TRUE(preset.tapToInteract);
  EXPECT_TRUE(preset.autoAimAssist);
  EXPECT_TRUE(preset.autoTurnWithMovement);
  EXPECT_TRUE(preset.autoAttackOnLock);
  EXPECT_GT(preset.touchCursorOffsetY, 0.0f);
  EXPECT_GT(preset.aimStickAutoFireThreshold, 0.5f);
}

TEST(MobileControls, TabletBundledSpritesExistForAllModesAndPressStates) {
  String assets = File::relativeTo(File::dirName(__FILE__), "../../assets");
  for (auto const& element : defaultTouchElements(MobileTouchLayout::Tablet)) {
    if (element.sprite.empty()) {
      EXPECT_TRUE(touchElementSprite(element, false, 0, 0).empty());
      continue;
    }
    for (unsigned mode = 0; mode < 4; ++mode) {
      for (bool held : {false, true}) {
        auto path = touchElementSprite(element, held, mode, mode % 2);
        EXPECT_TRUE(File::isFile(File::relativeTo(assets, path))) << path.utf8Ptr();
      }
    }
  }
}

TEST(MobileControls, DragToAimButtonMovesCursorWhileHoldingMouseAction) {
  TouchDriver d;
  MobileTouchConfig config;
  config.directTouchGestures = false;
  d.adapter.setConfig(config);

  MobileTouchElement primary;
  primary.id = "aimLeftHand";
  primary.kind = MobileTouchElementKind::Button;
  primary.position = {0.85f, 0.75f};
  primary.action = mouseAction(MouseButton::Left);
  primary.pressMode = MobileTouchPressMode::Hold;
  primary.dragToAim = true;
  d.adapter.setElements({primary});

  auto downEvents = d.finger(SDL_EVENT_FINGER_DOWN, 1, 0.85f, 0.75f);
  bool pressedLeft = false;
  Vec2F downPos;
  for (auto const& e : downEvents) {
    if (auto down = e.ptr<MouseButtonDownEvent>()) {
      pressedLeft = (down->mouseButton == MouseButton::Left);
      downPos = down->mousePosition;
    }
  }
  ASSERT_TRUE(pressedLeft);
  // Starts from center (500, 250 in 1000x500), not snapped to the button corner (850, 125).
  EXPECT_NEAR(500.0f, downPos[0], 1.0f);
  EXPECT_NEAR(250.0f, downPos[1], 1.0f);

  // Tiny jitter inside deadband should not emit cursor movement.
  auto tinyMove = d.finger(SDL_EVENT_FINGER_MOTION, 1, 0.852f, 0.75f);
  EXPECT_FALSE(tinyMove.any([](auto const& e) { return e.template is<MouseMoveEvent>(); }));

  // Larger slide engages drag-to-aim, then subsequent motion moves the cursor relatively.
  d.finger(SDL_EVENT_FINGER_MOTION, 1, 0.88f, 0.75f);
  auto dragMove = d.finger(SDL_EVENT_FINGER_MOTION, 1, 0.92f, 0.70f);
  Vec2F movedPos;
  bool gotMove = false;
  for (auto const& e : dragMove) {
    if (auto mm = e.ptr<MouseMoveEvent>()) {
      movedPos = mm->mousePosition;
      gotMove = true;
    }
  }
  ASSERT_TRUE(gotMove);
  EXPECT_GT(movedPos[0], downPos[0] + 10.0f);
  EXPECT_GT(movedPos[1], downPos[1] + 10.0f);

  auto upEvents = d.finger(SDL_EVENT_FINGER_UP, 1, 0.92f, 0.70f);
  EXPECT_TRUE(upEvents.any([](auto const& e) {
    auto up = e.template ptr<MouseButtonUpEvent>();
    return up && up->mouseButton == MouseButton::Left;
  }));
}

TEST(MobileControls, TouchscreenCursorOffsetLiftsGameplayCursorWithoutAffectingMenus) {
  TouchDriver d;
  MobileTouchConfig config;
  config.directTouchGestures = true;
  config.directTouchGestureMode = DirectTouchGestureMode::Touchscreen;
  config.touchCursorOffsetY = 60.0f;
  d.adapter.setConfig(config);
  d.adapter.setElements({});

  auto gameplayDown = d.finger(SDL_EVENT_FINGER_DOWN, 1, 0.5f, 0.6f);
  ASSERT_TRUE(gameplayDown.any([](auto const& e) { return e.template is<MouseMoveEvent>(); }));
  Vec2F gameplayPos = gameplayDown[0].get<MouseMoveEvent>().mousePosition;
  // Screen y=0.6 on height=500 is screenY=300 => inputY=200 without offset; lifting up increases inputY.
  EXPECT_GT(gameplayPos[1], 240.0f);
  d.finger(SDL_EVENT_FINGER_UP, 1, 0.5f, 0.6f);

  d.adapter.beginFrame();
  d.adapter.setInterfaceObstructed(true);
  d.adapter.endFrame();
  auto menuDown = d.finger(SDL_EVENT_FINGER_DOWN, 2, 0.5f, 0.6f);
  ASSERT_TRUE(menuDown.any([](auto const& e) { return e.template is<MouseMoveEvent>(); }));
  Vec2F menuPos = menuDown[0].get<MouseMoveEvent>().mousePosition;
  EXPECT_NEAR(200.0f, menuPos[1], 1.0f);
}

TEST(MobileControls, TouchpadRightZoneOnlyIgnoresLeftEdgeDrags) {
  TouchDriver d;
  MobileTouchConfig config;
  config.directTouchGestures = true;
  config.directTouchGestureMode = DirectTouchGestureMode::Touchpad;
  config.touchpadRightZoneOnly = true;
  d.adapter.setConfig(config);
  d.adapter.setElements({});

  // Left-side drag (x=0.20 < 0.38) should be suppressed from aiming.
  d.finger(SDL_EVENT_FINGER_DOWN, 1, 0.20f, 0.5f);
  auto leftMotion = d.finger(SDL_EVENT_FINGER_MOTION, 1, 0.35f, 0.5f);
  EXPECT_FALSE(leftMotion.any([](auto const& e) { return e.template is<MouseMoveEvent>(); }));
  d.finger(SDL_EVENT_FINGER_UP, 1, 0.35f, 0.5f);

  // Right-side drag (x=0.70 >= 0.38) moves the cursor.
  d.finger(SDL_EVENT_FINGER_DOWN, 2, 0.70f, 0.5f);
  auto rightMotion = d.finger(SDL_EVENT_FINGER_MOTION, 2, 0.80f, 0.5f);
  EXPECT_TRUE(rightMotion.any([](auto const& e) { return e.template is<MouseMoveEvent>(); }));
}

TEST(MobileControls, TouchpadSensitivityAndAccelerationScaleCursorDelta) {
  auto runSwipe = [&](float sens, float accel, int sleepMsBetweenMoves) {
    TouchDriver d;
    MobileTouchConfig config;
    config.directTouchGestures = true;
    config.directTouchGestureMode = DirectTouchGestureMode::Touchpad;
    config.touchpadSensitivity = sens;
    config.touchpadAcceleration = accel;
    d.adapter.setConfig(config);
    d.adapter.setElements({});
    d.finger(SDL_EVENT_FINGER_DOWN, 1, 0.60f, 0.5f);
    std::this_thread::sleep_for(std::chrono::milliseconds(sleepMsBetweenMoves));
    auto events = d.finger(SDL_EVENT_FINGER_MOTION, 1, 0.70f, 0.5f);
    return events[0].get<MouseMoveEvent>().mousePosition[0] - 500.0f;
  };

  float linear1x = runSwipe(1.0f, 0.0f, 16);
  EXPECT_NEAR(100.0f, linear1x, 1.0f);

  float linear2x = runSwipe(2.0f, 0.0f, 16);
  EXPECT_NEAR(200.0f, linear2x, 1.0f);

  float slowAccel = runSwipe(1.0f, 1.5f, 95);
  float fastAccel = runSwipe(1.0f, 1.5f, 8);
  EXPECT_GT(fastAccel, slowAccel * 1.4f);
}

TEST(MobileControls, FloatingJoystickCentersOnTouchDownWithoutInitialJump) {
  TouchDriver d;
  MobileTouchConfig config;
  config.floatingJoysticks = true;
  config.directTouchGestures = false;
  d.adapter.setConfig(config);

  MobileTouchElement aim;
  aim.id = "aim";
  aim.kind = MobileTouchElementKind::AimJoystick;
  aim.position = {0.75f, 0.5f};
  aim.size = 1.5f;
  d.adapter.setElements({aim});

  // Touch down offset from widget center (0.78 != 0.75): should not emit DirectionalAimEvent yet.
  auto downEvents = d.finger(SDL_EVENT_FINGER_DOWN, 1, 0.78f, 0.5f);
  EXPECT_FALSE(downEvents.any([](auto const& e) { return e.template is<DirectionalAimEvent>(); }));
  EXPECT_FALSE(downEvents.any([](auto const& e) { return e.template is<MouseButtonDownEvent>(); }));

  // Dragging right from the touch-down origin (0.78 -> 0.85) now emits directional aim.
  auto moveEvents = d.finger(SDL_EVENT_FINGER_MOTION, 1, 0.85f, 0.5f);
  EXPECT_TRUE(moveEvents.any([](auto const& e) { return e.template is<DirectionalAimEvent>(); }));
}

TEST(MobileControls, AimStickOuterRingAutoFireThresholdRespectsInnerAimZone) {
  TouchDriver d;
  MobileTouchConfig config;
  config.revamped = true;
  config.directTouchGestures = false;
  config.deadzone = 0.15f;
  config.aimStickAutoFireThreshold = 0.80f;
  d.adapter.setConfig(config);

  MobileTouchElement aim;
  aim.id = "aim";
  aim.kind = MobileTouchElementKind::AimJoystick;
  aim.position = {0.75f, 0.5f};
  aim.size = 1.5f;
  d.adapter.setElements({aim});

  // Inner deflection (~45% of radius): aims but does NOT auto-fire.
  // controlRadius on 1000x500 is 56 * (500/720) = 38.89, elementRadius = 38.89 * 1.5 = 58.33px.
  // +26px => +0.026 on width 1000 => ~44.6% radius => rescaled ~0.35 < 0.80.
  auto inner = d.finger(SDL_EVENT_FINGER_DOWN, 1, 0.776f, 0.5f);
  EXPECT_TRUE(inner.any([](auto const& e) { return e.template is<DirectionalAimEvent>(); }));
  EXPECT_FALSE(inner.any([](auto const& e) { return e.template is<MouseButtonDownEvent>(); }));

  // Push to outer edge (+56px => 0.806): fires left hand.
  auto outer = d.finger(SDL_EVENT_FINGER_MOTION, 1, 0.806f, 0.5f);
  EXPECT_TRUE(outer.any([](auto const& e) {
    auto down = e.template ptr<MouseButtonDownEvent>();
    return down && down->mouseButton == MouseButton::Left;
  }));

  // Pull back inside threshold: releases left hand.
  auto pulledBack = d.finger(SDL_EVENT_FINGER_MOTION, 1, 0.776f, 0.5f);
  EXPECT_TRUE(pulledBack.any([](auto const& e) {
    auto up = e.template ptr<MouseButtonUpEvent>();
    return up && up->mouseButton == MouseButton::Left;
  }));
}

TEST(MobileControls, PreciseAimIsFrameRateIndependentAndCurved) {
  auto measureDisplacement = [&](float touchX, int frames, int frameMs) {
    TouchDriver d;
    MobileTouchConfig config;
    config.directTouchGestures = false;
    config.deadzone = 0.15f;
    d.adapter.setConfig(config);
    MobileTouchElement aim;
    aim.id = "aim";
    aim.kind = MobileTouchElementKind::AimJoystick;
    aim.position = {0.75f, 0.5f};
    aim.size = 1.5f;
    aim.preciseAim = true;
    d.adapter.setElements({aim});
    d.finger(SDL_EVENT_FINGER_DOWN, 1, touchX, 0.5f);
    Vec2F latest{500.0f, 250.0f};
    for (int i = 0; i < frames; ++i) {
      std::this_thread::sleep_for(std::chrono::milliseconds(frameMs));
      d.adapter.beginFrame();
      d.adapter.endFrame();
      List<InputEvent> batch;
      d.adapter.appendGeneratedEvents(batch);
      for (auto const& e : batch) {
        if (auto mm = e.ptr<MouseMoveEvent>())
          latest = mm->mousePosition;
      }
    }
    return latest[0] - 500.0f;
  };

  // Equal total elapsed time (~120ms) at 30fps (3x40ms) vs 60fps (6x20ms) should produce similar displacement.
  float dispSlowFrames = measureDisplacement(0.80f, 3, 40);
  float dispFastFrames = measureDisplacement(0.80f, 6, 20);
  EXPECT_GT(dispSlowFrames, 5.0f);
  EXPECT_NEAR(dispSlowFrames, dispFastFrames, dispFastFrames * 0.45f);

  // Small deflection (0.772) should be much slower than half/full deflection due to exponent 2.1 curve.
  float gentle = measureDisplacement(0.772f, 4, 25);
  float full = measureDisplacement(0.810f, 4, 25);
  EXPECT_GT(full, gentle * 4.0f);
}

TEST(MobileControls, TabletControlRadiusCapsGiantTabletButtons) {
  Vec2U tabletWindow{2560, 1600};
  float tabletScale = 2.0f;
  MobileTouchInputAdapter tabletAdapter(&tabletWindow, &tabletWindow, &tabletScale);
  MobileTouchConfig tabletCfg;
  tabletCfg.revamped = true;
  tabletCfg.tabletMode = true;
  tabletCfg.directTouchGestures = false;
  tabletAdapter.setConfig(tabletCfg);

  MobileTouchElement cornerProbe;
  cornerProbe.id = "probe";
  cornerProbe.kind = MobileTouchElementKind::Button;
  cornerProbe.position = {0.5f, 0.5f};
  cornerProbe.size = 1.0f;
  cornerProbe.action = keyAction(Key::Space);
  tabletAdapter.setElements({cornerProbe});

  // In non-tablet revamped on 2560x1600, radius = 56 * (1600/720) = 124.4px, 0.66*r = 82.1px.
  // In tablet mode with displayScale=2, cap = 48 * 2 = 96px, 0.66*r = 63.36px.
  // Offset +72px (0.5 + 72/2560 = 0.528125) would hit non-tablet revamped, but must miss capped tablet button!
  SDL_Event e{};
  e.type = SDL_EVENT_FINGER_DOWN;
  e.tfinger.fingerID = 1;
  e.tfinger.x = 0.528125f;
  e.tfinger.y = 0.5f;
  tabletAdapter.beginFrame();
  tabletAdapter.processSdlEvent(e);
  tabletAdapter.endFrame();
  List<InputEvent> events;
  tabletAdapter.appendGeneratedEvents(events);
  EXPECT_FALSE(events.any([](auto const& ev) { return ev.template is<KeyDownEvent>(); }));
}

TEST(MobileControls, TabletLayoutJsonRoundTripAndMigrationSkipsLegacyPagerButtons) {
  MobileTouchElement slider;
  slider.id = "hotbarSlider";
  slider.kind = MobileTouchElementKind::HotbarSlider;
  slider.position = {0.86f, 0.50f};
  slider.size = 1.35f;
  slider.vertical = true;
  slider.hideWhenWindowsOpen = true;

  MobileTouchElement autoAimBtn;
  autoAimBtn.id = "customAutoAim";
  autoAimBtn.kind = MobileTouchElementKind::Button;
  autoAimBtn.action = autoAimToggleAction();

  Json elementRoundTrip = JsonArray{jsonFromTouchElement(slider), jsonFromTouchElement(autoAimBtn)};
  MobileTouchElement parsedSlider = touchElementFromJson(elementRoundTrip.get(0), MobileTouchElement{});
  EXPECT_EQ(MobileTouchElementKind::HotbarSlider, parsedSlider.kind);
  EXPECT_TRUE(parsedSlider.vertical);
  EXPECT_NEAR(1.35f, parsedSlider.size, 0.001f);

  MobileTouchElement parsedAutoAim = touchElementFromJson(elementRoundTrip.get(1), MobileTouchElement{});
  EXPECT_EQ(MobileTouchActionKind::AutoAimToggle, parsedAutoAim.action.kind);

  // Old tablet config lacking hotbarSlider drops stale hotbarPrevious/hotbarNext while keeping slider.
  Json oldConfig = JsonObject{{"touch", JsonObject{
    {"layout", "tablet"},
    {"tabletElements", JsonArray{
      JsonObject{{"id", "hotbarPrevious"}, {"kind", "button"}, {"enabled", true}},
      JsonObject{{"id", "hotbarNext"}, {"kind", "button"}, {"enabled", true}},
      JsonObject{{"id", "jump"}, {"kind", "button"}, {"position", JsonArray{0.91f, 0.55f}}}
    }}
  }}};
  auto migrated = touchElementsFromConfig(oldConfig);
  EXPECT_FALSE(std::any_of(migrated.begin(), migrated.end(), [](auto const& el) {
    return el.id == "hotbarPrevious" || el.id == "hotbarNext";
  }));
  EXPECT_TRUE(std::any_of(migrated.begin(), migrated.end(), [](auto const& el) {
    return el.id == "hotbarSlider" && el.kind == MobileTouchElementKind::HotbarSlider;
  }));
}

TEST(MobileControls, HotbarSliderHorizontalAndVerticalSelectSlotsOneToSix) {
  TouchDriver d;
  MobileTouchConfig config;
  config.revamped = true;
  config.directTouchGestures = false;
  d.adapter.setConfig(config);

  MobileTouchElement slider;
  slider.id = "hotbarSlider";
  slider.kind = MobileTouchElementKind::HotbarSlider;
  slider.position = {0.5f, 0.90f};
  slider.size = 1.0f;
  slider.vertical = false;
  d.adapter.setElements({slider});

  auto hasKeyDown = [](List<InputEvent> const& evs, Key k) {
    return evs.any([k](auto const& e) {
      auto kd = e.template ptr<KeyDownEvent>();
      return kd && kd->key == k;
    });
  };

  // Horizontal drag from left slot 1 (~0.415) -> middle slot 3 (~0.485) -> right slot 6 (~0.585)
  EXPECT_TRUE(hasKeyDown(d.finger(SDL_EVENT_FINGER_DOWN, 1, 0.415f, 0.90f), Key::One));
  EXPECT_TRUE(hasKeyDown(d.finger(SDL_EVENT_FINGER_MOTION, 1, 0.485f, 0.90f), Key::Three));
  EXPECT_TRUE(hasKeyDown(d.finger(SDL_EVENT_FINGER_MOTION, 1, 0.585f, 0.90f), Key::Six));
  d.finger(SDL_EVENT_FINGER_UP, 1, 0.585f, 0.90f);

  // Switch to vertical orientation at center and slide top (1) -> bottom (6)
  slider.position = {0.5f, 0.5f};
  slider.vertical = true;
  d.adapter.setElements({slider});
  EXPECT_TRUE(hasKeyDown(d.finger(SDL_EVENT_FINGER_DOWN, 2, 0.5f, 0.33f), Key::One));
  EXPECT_TRUE(hasKeyDown(d.finger(SDL_EVENT_FINGER_MOTION, 2, 0.5f, 0.67f), Key::Six));
}

TEST(MobileControls, HudHitTestAllowsDirectTapAndUiPointerSuppressesTinyJitter) {
  TouchDriver d;
  MobileTouchConfig config;
  config.revamped = true;
  config.directTouchGestures = true;
  config.directTouchGestureMode = DirectTouchGestureMode::Touchpad;
  config.directTouchSingleAction = noneAction();
  d.adapter.setConfig(config);
  d.adapter.setElements({});
  d.adapter.setHudHitTest([](Vec2F const& inputPos) {
    return inputPos[0] > 800.0f && inputPos[1] > 400.0f;
  });

  // Top-right HUD tap (screen y=0.10 => inputY=450) must click Left without Touchpad dragging
  auto down = d.finger(SDL_EVENT_FINGER_DOWN, 1, 0.92f, 0.10f);
  ASSERT_TRUE(down.any([](auto const& e) {
    auto md = e.template ptr<MouseButtonDownEvent>();
    return md && md->mouseButton == MouseButton::Left;
  }));

  // Sub-threshold touch jitter (~4px) must not shift cursor off the button before release
  auto jitter = d.finger(SDL_EVENT_FINGER_MOTION, 1, 0.923f, 0.104f);
  EXPECT_FALSE(jitter.any([](auto const& e) { return e.template is<MouseMoveEvent>(); }));

  auto up = d.finger(SDL_EVENT_FINGER_UP, 1, 0.923f, 0.104f);
  bool releasedAtOrigin = false;
  for (auto const& e : up) {
    if (auto mu = e.ptr<MouseButtonUpEvent>()) {
      if (mu->mouseButton == MouseButton::Left)
        releasedAtOrigin = (mu->mousePosition - Vec2F(920.0f, 450.0f)).magnitude() < 1.0f;
    }
  }
  EXPECT_TRUE(releasedAtOrigin);
}

TEST(MobileControls, TapToInteractWorksInAimAndLeftZonesWithoutFiringWeapon) {
  TouchDriver d;
  MobileTouchConfig config;
  applyTabletPresetConfig(config);
  d.adapter.setConfig(config);
  d.adapter.setElements({});

  List<Vec2F> tappedCoords;
  d.adapter.setInteractTapHandler([&](Vec2F const& p) {
    tappedCoords.append(p);
    return true;
  });

  // Right-side Touchpad tap
  auto downR = d.finger(SDL_EVENT_FINGER_DOWN, 1, 0.70f, 0.40f);
  auto upR = d.finger(SDL_EVENT_FINGER_UP, 1, 0.70f, 0.40f);
  EXPECT_FALSE(downR.any([](auto const& e) { return e.template is<MouseButtonDownEvent>(); }));
  EXPECT_FALSE(upR.any([](auto const& e) { return e.template is<MouseButtonDownEvent>(); }));
  ASSERT_EQ(1u, tappedCoords.size());
  EXPECT_NEAR(700.0f, tappedCoords[0][0], 1.5f);

  // Left-side SuppressedTap zone tap
  auto downL = d.finger(SDL_EVENT_FINGER_DOWN, 2, 0.20f, 0.40f);
  auto upL = d.finger(SDL_EVENT_FINGER_UP, 2, 0.20f, 0.40f);
  EXPECT_FALSE(downL.any([](auto const& e) { return e.template is<MouseButtonDownEvent>(); }));
  EXPECT_FALSE(upL.any([](auto const& e) { return e.template is<MouseButtonDownEvent>(); }));
  ASSERT_EQ(2u, tappedCoords.size());
  EXPECT_NEAR(200.0f, tappedCoords[1][0], 1.5f);
}

TEST(MobileControls, AutoAimAutoAttackAndAutoTurnRespectToolsManualOverrideAndToggle) {
  TouchDriver d;
  MobileTouchConfig config;
  applyTabletPresetConfig(config);
  d.adapter.setConfig(config);

  MobileTouchElement moveStick;
  moveStick.id = "joystick";
  moveStick.kind = MobileTouchElementKind::Joystick;
  moveStick.position = {0.10f, 0.80f};
  moveStick.size = 1.0f;

  MobileTouchElement toggleBtn;
  toggleBtn.id = "autoAim";
  toggleBtn.kind = MobileTouchElementKind::Button;
  toggleBtn.position = {0.80f, 0.20f};
  toggleBtn.size = 1.0f;
  toggleBtn.action = autoAimToggleAction();
  toggleBtn.pressMode = MobileTouchPressMode::SinglePress;

  d.adapter.setElements({moveStick, toggleBtn});

  MobileCombatState combat;
  combat.inWorld = true;
  combat.playerScreenPos = {500.0f, 250.0f};
  combat.combatItemEquipped = true;
  combat.manualAimBlocked = false;
  combat.hasLockTarget = true;
  combat.targetScreenPos = {740.0f, 280.0f};
  combat.targetInAutoAttackRange = true;

  auto stepCombat = [&]() {
    d.adapter.beginFrame();
    d.adapter.setCombatState(combat);
    d.adapter.endFrame();
    List<InputEvent> out;
    d.adapter.appendGeneratedEvents(out);
    return out;
  };

  // Locks onto enemy & fires auto-attack Left mouse
  auto ev1 = stepCombat();
  EXPECT_TRUE(ev1.any([](auto const& e) {
    auto mm = e.template ptr<MouseMoveEvent>();
    return mm && (mm->mousePosition - Vec2F(740.0f, 280.0f)).magnitude() < 2.0f;
  }));
  EXPECT_TRUE(ev1.any([](auto const& e) {
    auto md = e.template ptr<MouseButtonDownEvent>();
    return md && md->mouseButton == MouseButton::Left;
  }));

  // Equipping Matter Manipulator / mining tool releases auto-attack immediately
  combat.manualAimBlocked = true;
  auto evBlocked = stepCombat();
  EXPECT_TRUE(evBlocked.any([](auto const& e) {
    auto mu = e.template ptr<MouseButtonUpEvent>();
    return mu && mu->mouseButton == MouseButton::Left;
  }));

  // Re-equipping weapon re-engages, then AutoAimToggle disarms cleanly
  combat.manualAimBlocked = false;
  stepCombat();
  d.finger(SDL_EVENT_FINGER_DOWN, 5, 0.80f, 0.20f);
  auto evToggledOff = d.finger(SDL_EVENT_FINGER_UP, 5, 0.80f, 0.20f);
  EXPECT_TRUE(evToggledOff.any([](auto const& e) {
    auto mu = e.template ptr<MouseButtonUpEvent>();
    return mu && mu->mouseButton == MouseButton::Left;
  }));

  // Auto-turn with movement when no enemy is locked
  combat.hasLockTarget = false;
  combat.targetInAutoAttackRange = false;
  d.finger(SDL_EVENT_FINGER_DOWN, 6, 0.10f, 0.80f);
  auto evTurnLeft = d.finger(SDL_EVENT_FINGER_MOTION, 6, 0.05f, 0.80f);
  Vec2F turnedPos{9999.0f, 0.0f};
  for (auto const& e : evTurnLeft) {
    if (auto mm = e.ptr<MouseMoveEvent>())
      turnedPos = mm->mousePosition;
  }
  EXPECT_LT(turnedPos[0], combat.playerScreenPos[0] - 50.0f);
}

TEST(MobileControls, PauseToggleJsonHandlerAndTabletDefaults) {
  auto pauseAct = pauseToggleAction();
  EXPECT_EQ(MobileTouchActionKind::PauseToggle, pauseAct.kind);
  EXPECT_EQ(String("Pause Toggle"), actionName(pauseAct));
  auto parsedPause = touchActionFromJson(jsonFromTouchAction(pauseAct), noneAction());
  EXPECT_EQ(MobileTouchActionKind::PauseToggle, parsedPause.kind);

  MobileTouchConfig preset;
  applyTabletPresetConfig(preset);
  EXPECT_TRUE(preset.hideTopRightHud);
  EXPECT_TRUE(preset.pauseOnInventory);

  auto tablet = defaultTouchElements(MobileTouchLayout::Tablet);
  bool foundPause = false, foundFreelook = false, foundAstrolabe = false;
  for (auto const& el : tablet) {
    if (el.id == "pause") {
      foundPause = true;
      EXPECT_EQ(MobileTouchActionKind::PauseToggle, el.action.kind);
      EXPECT_FALSE(el.hideWhenWindowsOpen);
    } else if (el.id == "freelook") {
      foundFreelook = true;
      EXPECT_TRUE(el.dragToAim);
    } else if (el.id == "astrolabe") {
      foundAstrolabe = true;
      EXPECT_EQ(MobileTouchActionKind::ActionWheel, el.action.kind);
      EXPECT_FALSE(el.hideWhenWindowsOpen);
    }
  }
  EXPECT_TRUE(foundPause);
  EXPECT_TRUE(foundFreelook);
  EXPECT_TRUE(foundAstrolabe);

  bool foundRevampedFreelook = false;
  for (auto const& el : defaultTouchElements(MobileTouchLayout::Revamped)) {
    if (el.id == "freelook") {
      foundRevampedFreelook = true;
      EXPECT_TRUE(el.dragToAim);
    }
  }
  EXPECT_TRUE(foundRevampedFreelook);

  // Saved layouts omitting "dragToAim" on "freelook" migrate to dragToAim = true; explicit false is preserved.
  Json migratedCfg = JsonObject{{"touch", JsonObject{
    {"layout", "tablet"},
    {"tabletElements", JsonArray{
      JsonObject{{"id", "freelook"}, {"kind", "button"}, {"position", JsonArray{0.125f, 0.58f}}}
    }}
  }}};
  bool migratedFreelook = false;
  for (auto const& el : touchElementsFromConfig(migratedCfg)) {
    if (el.id == "freelook")
      migratedFreelook = el.dragToAim;
  }
  EXPECT_TRUE(migratedFreelook);

  Json explicitOffCfg = JsonObject{{"touch", JsonObject{
    {"layout", "tablet"},
    {"tabletElements", JsonArray{
      JsonObject{{"id", "freelook"}, {"kind", "button"}, {"dragToAim", false}}
    }}
  }}};
  bool explicitOffFreelook = true;
  for (auto const& el : touchElementsFromConfig(explicitOffCfg)) {
    if (el.id == "freelook")
      explicitOffFreelook = el.dragToAim;
  }
  EXPECT_FALSE(explicitOffFreelook);

  // Fallback Escape pulse when no handler is bound, and pure callback invocation when bound.
  TouchDriver d;
  d.adapter.setConfig(preset);
  d.adapter.setElements(tablet);

  auto fallbackDown = d.finger(SDL_EVENT_FINGER_DOWN, 1, 0.030f, 0.125f);
  EXPECT_TRUE(fallbackDown.any([](auto const& e) {
    auto kd = e.template ptr<KeyDownEvent>();
    return kd && kd->key == Key::Escape;
  }));
  d.finger(SDL_EVENT_FINGER_UP, 1, 0.030f, 0.125f);
  std::this_thread::sleep_for(std::chrono::milliseconds(65));
  d.adapter.beginFrame();
  d.adapter.endFrame();
  List<InputEvent> pulseUp;
  d.adapter.appendGeneratedEvents(pulseUp);
  EXPECT_TRUE(pulseUp.any([](auto const& e) {
    auto ku = e.template ptr<KeyUpEvent>();
    return ku && ku->key == Key::Escape;
  }));

  int toggleCount = 0;
  d.adapter.setPauseToggleHandler([&]() { ++toggleCount; });

  // Activate Walk toggle first, then toggle pause and confirm held toggle is not wiped by cancelAll().
  auto shiftDown = d.finger(SDL_EVENT_FINGER_DOWN, 2, 0.050f, 0.57f);
  EXPECT_TRUE(shiftDown.any([](auto const& e) {
    auto kd = e.template ptr<KeyDownEvent>();
    return kd && kd->key == Key::LShift;
  }));
  d.finger(SDL_EVENT_FINGER_UP, 2, 0.050f, 0.57f);

  auto pauseDown = d.finger(SDL_EVENT_FINGER_DOWN, 3, 0.030f, 0.125f);
  EXPECT_EQ(1, toggleCount);
  EXPECT_FALSE(pauseDown.any([](auto const& e) { return e.template is<KeyDownEvent>(); }));
  EXPECT_FALSE(pauseDown.any([](auto const& e) { return e.template is<KeyUpEvent>(); }));
  d.finger(SDL_EVENT_FINGER_UP, 3, 0.030f, 0.125f);

  // Toggling Walk again must release LShift, proving toggle state survived PauseToggle.
  auto shiftToggleOff = d.finger(SDL_EVENT_FINGER_DOWN, 4, 0.050f, 0.57f);
  EXPECT_TRUE(shiftToggleOff.any([](auto const& e) {
    auto ku = e.template ptr<KeyUpEvent>();
    return ku && ku->key == Key::LShift;
  }));
  d.finger(SDL_EVENT_FINGER_UP, 4, 0.050f, 0.57f);
}

TEST(MobileControls, RightClickReleasesAutoAttackAndSuppressesBriefly) {
  TouchDriver d;
  MobileTouchConfig config;
  applyTabletPresetConfig(config);
  d.adapter.setConfig(config);
  d.adapter.setElements(defaultTouchElements(MobileTouchLayout::Tablet));

  MobileCombatState combat;
  combat.inWorld = true;
  combat.playerScreenPos = {500.0f, 250.0f};
  combat.combatItemEquipped = true;
  combat.hasLockTarget = true;
  combat.targetScreenPos = {740.0f, 280.0f};
  combat.targetInAutoAttackRange = true;

  auto stepCombat = [&]() {
    d.adapter.beginFrame();
    d.adapter.setCombatState(combat);
    d.adapter.endFrame();
    List<InputEvent> out;
    d.adapter.appendGeneratedEvents(out);
    return out;
  };

  auto evInit = stepCombat();
  EXPECT_TRUE(evInit.any([](auto const& e) {
    auto md = e.template ptr<MouseButtonDownEvent>();
    return md && md->mouseButton == MouseButton::Left;
  }));

  // Pressing aimRightHand must immediately release autoAttack Left and press Right.
  auto evRightDown = d.finger(SDL_EVENT_FINGER_DOWN, 1, 0.78f, 0.82f);
  EXPECT_TRUE(evRightDown.any([](auto const& e) {
    auto mu = e.template ptr<MouseButtonUpEvent>();
    return mu && mu->mouseButton == MouseButton::Left;
  }));
  EXPECT_TRUE(evRightDown.any([](auto const& e) {
    auto md = e.template ptr<MouseButtonDownEvent>();
    return md && md->mouseButton == MouseButton::Right;
  }));

  auto evHeld = stepCombat();
  EXPECT_FALSE(evHeld.any([](auto const& e) {
    auto md = e.template ptr<MouseButtonDownEvent>();
    return md && md->mouseButton == MouseButton::Left;
  }));

  // Releasing Right emits MouseButtonUpEvent(Right) and suppresses autoAttack briefly.
  auto evRightUp = d.finger(SDL_EVENT_FINGER_UP, 1, 0.78f, 0.82f);
  EXPECT_TRUE(evRightUp.any([](auto const& e) {
    auto mu = e.template ptr<MouseButtonUpEvent>();
    return mu && mu->mouseButton == MouseButton::Right;
  }));
  EXPECT_FALSE(evRightUp.any([](auto const& e) {
    auto md = e.template ptr<MouseButtonDownEvent>();
    return md && md->mouseButton == MouseButton::Left;
  }));

  std::this_thread::sleep_for(std::chrono::milliseconds(60));
  auto evDuringCooldown = stepCombat();
  EXPECT_FALSE(evDuringCooldown.any([](auto const& e) {
    auto md = e.template ptr<MouseButtonDownEvent>();
    return md && md->mouseButton == MouseButton::Left;
  }));

  std::this_thread::sleep_for(std::chrono::milliseconds(300));
  auto evAfterCooldown = stepCombat();
  EXPECT_TRUE(evAfterCooldown.any([](auto const& e) {
    auto md = e.template ptr<MouseButtonDownEvent>();
    return md && md->mouseButton == MouseButton::Left;
  }));
}

TEST(MobileControls, ManualLeftPressWhileAutoAttackActiveEmitsDownAndUp) {
  TouchDriver d;
  MobileTouchConfig config;
  applyTabletPresetConfig(config);
  d.adapter.setConfig(config);
  d.adapter.setElements(defaultTouchElements(MobileTouchLayout::Tablet));

  MobileCombatState combat;
  combat.inWorld = true;
  combat.playerScreenPos = {500.0f, 250.0f};
  combat.combatItemEquipped = true;
  combat.hasLockTarget = true;
  combat.targetScreenPos = {740.0f, 280.0f};
  combat.targetInAutoAttackRange = true;

  d.adapter.beginFrame();
  d.adapter.setCombatState(combat);
  d.adapter.endFrame();
  List<InputEvent> initEvents;
  d.adapter.appendGeneratedEvents(initEvents);
  ASSERT_TRUE(initEvents.any([](auto const& e) {
    auto md = e.template ptr<MouseButtonDownEvent>();
    return md && md->mouseButton == MouseButton::Left;
  }));

  // Manual press on aimLeftHand drops autoAttack first (Up) then emits fresh manual Down.
  auto downEvents = d.finger(SDL_EVENT_FINGER_DOWN, 1, 0.88f, 0.74f);
  int upIndex = -1, downIndex = -1;
  for (size_t i = 0; i < downEvents.size(); ++i) {
    if (auto mu = downEvents[i].ptr<MouseButtonUpEvent>()) {
      if (mu->mouseButton == MouseButton::Left && upIndex < 0)
        upIndex = (int)i;
    }
    if (auto md = downEvents[i].ptr<MouseButtonDownEvent>()) {
      if (md->mouseButton == MouseButton::Left)
        downIndex = (int)i;
    }
  }
  ASSERT_GE(upIndex, 0);
  ASSERT_GT(downIndex, upIndex);

  // Releasing aimLeftHand emits MouseButtonUpEvent(Left) so charge weapons swing instead of staying held.
  auto upEvents = d.finger(SDL_EVENT_FINGER_UP, 1, 0.88f, 0.74f);
  EXPECT_TRUE(upEvents.any([](auto const& e) {
    auto mu = e.template ptr<MouseButtonUpEvent>();
    return mu && mu->mouseButton == MouseButton::Left;
  }));
  EXPECT_FALSE(upEvents.any([](auto const& e) {
    auto md = e.template ptr<MouseButtonDownEvent>();
    return md && md->mouseButton == MouseButton::Left;
  }));
}

TEST(MobileControls, ChargeWeaponAutoAttackPulsesInsteadOfLatchingForever) {
  TouchDriver d;
  MobileTouchConfig config;
  applyTabletPresetConfig(config);
  d.adapter.setConfig(config);
  d.adapter.setElements({});

  MobileCombatState combat;
  combat.inWorld = true;
  combat.playerScreenPos = {500.0f, 250.0f};
  combat.combatItemEquipped = true;
  combat.chargeWeaponEquipped = true;
  combat.hasLockTarget = true;
  combat.targetScreenPos = {740.0f, 280.0f};
  combat.targetInAutoAttackRange = true;

  auto stepCombat = [&]() {
    d.adapter.beginFrame();
    d.adapter.setCombatState(combat);
    d.adapter.endFrame();
    List<InputEvent> out;
    d.adapter.appendGeneratedEvents(out);
    return out;
  };

  auto evStart = stepCombat();
  EXPECT_TRUE(evStart.any([](auto const& e) {
    auto md = e.template ptr<MouseButtonDownEvent>();
    return md && md->mouseButton == MouseButton::Left;
  }));

  // Sub-deadband (< 1.5px) target jitter should not spam MouseMoveEvent.
  combat.targetScreenPos = {740.4f, 280.4f};
  auto evTinyJitter = stepCombat();
  EXPECT_FALSE(evTinyJitter.any([](auto const& e) { return e.template is<MouseMoveEvent>(); }));

  // Past 520ms hold phase (within 680ms cycle): releases Left to swing/fire charge weapon.
  std::this_thread::sleep_for(std::chrono::milliseconds(540));
  auto evRelease = stepCombat();
  EXPECT_TRUE(evRelease.any([](auto const& e) {
    auto mu = e.template ptr<MouseButtonUpEvent>();
    return mu && mu->mouseButton == MouseButton::Left;
  }));

  // Past 680ms cycle boundary: starts next charge hold.
  std::this_thread::sleep_for(std::chrono::milliseconds(160));
  auto evNextCharge = stepCombat();
  EXPECT_TRUE(evNextCharge.any([](auto const& e) {
    auto md = e.template ptr<MouseButtonDownEvent>();
    return md && md->mouseButton == MouseButton::Left;
  }));
}

TEST(MobileControls, UiPointerDragStartsWithinFivePixelsAndFreelookPans) {
  TouchDriver d;
  d.adapter.setGameplayActive(false);
  d.finger(SDL_EVENT_FINGER_DOWN, 1, 0.500f, 0.500f);
  auto drag5px = d.finger(SDL_EVENT_FINGER_MOTION, 1, 0.505f, 0.500f);
  ASSERT_TRUE(drag5px.any([](auto const& e) { return e.template is<MouseMoveEvent>(); }));
  EXPECT_NEAR(505.0f, drag5px[0].get<MouseMoveEvent>().mousePosition[0], 0.5f);
  d.finger(SDL_EVENT_FINGER_UP, 1, 0.505f, 0.500f);

  // Freelook drag-to-aim pans smoothly with 1.75x multiplier and holds manual override.
  TouchDriver dCam;
  MobileTouchConfig config;
  applyTabletPresetConfig(config);
  dCam.adapter.setConfig(config);
  dCam.adapter.setElements(defaultTouchElements(MobileTouchLayout::Tablet));

  MobileCombatState combat;
  combat.inWorld = true;
  combat.playerScreenPos = {500.0f, 250.0f};
  combat.combatItemEquipped = true;
  combat.hasLockTarget = true;
  combat.targetScreenPos = {620.0f, 250.0f};

  dCam.adapter.beginFrame();
  dCam.adapter.setCombatState(combat);
  dCam.adapter.endFrame();
  List<InputEvent> initEvents;
  dCam.adapter.appendGeneratedEvents(initEvents);

  auto flDown = dCam.finger(SDL_EVENT_FINGER_DOWN, 1, 0.125f, 0.58f);
  EXPECT_TRUE(flDown.any([](auto const& e) {
    auto kd = e.template ptr<KeyDownEvent>();
    return kd && kd->key == Key::LCtrl;
  }));
  // Engage drag (> 0.12 * controlRadius ~= 4.7px), then swipe +20px right.
  dCam.finger(SDL_EVENT_FINGER_MOTION, 1, 0.135f, 0.58f);
  std::this_thread::sleep_for(std::chrono::milliseconds(16));
  auto flPan = dCam.finger(SDL_EVENT_FINGER_MOTION, 1, 0.155f, 0.58f);
  Vec2F pannedPos{0.0f, 0.0f};
  for (auto const& e : flPan) {
    if (auto mm = e.ptr<MouseMoveEvent>())
      pannedPos = mm->mousePosition;
  }
  EXPECT_GT(pannedPos[0], 645.0f);

  // Next frame keeps manual pan override instead of snapping back to lock target 620.
  dCam.adapter.beginFrame();
  dCam.adapter.setCombatState(combat);
  dCam.adapter.endFrame();
  List<InputEvent> nextEvents;
  dCam.adapter.appendGeneratedEvents(nextEvents);
  EXPECT_FALSE(nextEvents.any([](auto const& e) {
    auto mm = e.template ptr<MouseMoveEvent>();
    return mm && std::abs(mm->mousePosition[0] - 620.0f) < 5.0f;
  }));

  auto flUp = dCam.finger(SDL_EVENT_FINGER_UP, 1, 0.155f, 0.58f);
  EXPECT_TRUE(flUp.any([](auto const& e) {
    auto ku = e.template ptr<KeyUpEvent>();
    return ku && ku->key == Key::LCtrl;
  }));
}

TEST(MobileControls, AstrolabeDualModeTapOpensAndDragConfirmsAndLongHoldCancels) {
  TouchDriver d;
  MobileTouchConfig config;
  applyTabletPresetConfig(config);
  d.adapter.setConfig(config);
  auto elements = defaultTouchElements(MobileTouchLayout::Tablet);
  MobileTouchElement invWheel;
  invWheel.id = "invWheel";
  invWheel.kind = MobileTouchElementKind::Button;
  invWheel.position = {0.50f, 0.24f};
  invWheel.action = inventoryWheelAction();
  invWheel.pressMode = MobileTouchPressMode::SinglePress;
  elements.push_back(invWheel);
  d.adapter.setElements(elements);

  // 1) Quick tap on "astrolabe" (0.945, 0.24): opens without emitting confirm or cancel.
  auto tapDown = d.finger(SDL_EVENT_FINGER_DOWN, 1, 0.945f, 0.24f);
  ASSERT_TRUE(tapDown.any([](auto const& e) {
    auto aw = e.template ptr<ActionWheelEvent>();
    return aw && aw->open && !aw->confirm && !aw->cancel && aw->type == ActionWheelType::Actions;
  }));
  auto tapUp = d.finger(SDL_EVENT_FINGER_UP, 1, 0.945f, 0.24f);
  EXPECT_FALSE(tapUp.any([](auto const& e) { return e.template is<ActionWheelEvent>(); }));

  // 2) Hold & slide (>= 18px) & release: emits selection updates and confirm=true on release.
  d.finger(SDL_EVENT_FINGER_DOWN, 2, 0.945f, 0.24f);
  auto slideMotion = d.finger(SDL_EVENT_FINGER_MOTION, 2, 0.945f, 0.16f);
  ASSERT_TRUE(slideMotion.any([](auto const& e) {
    auto aw = e.template ptr<ActionWheelEvent>();
    return aw && !aw->open && !aw->confirm && !aw->cancel && aw->direction[1] > 0.3f;
  }));
  auto slideUp = d.finger(SDL_EVENT_FINGER_UP, 2, 0.945f, 0.16f);
  EXPECT_TRUE(slideUp.any([](auto const& e) {
    auto aw = e.template ptr<ActionWheelEvent>();
    return aw && !aw->open && aw->confirm && !aw->cancel && aw->direction[1] > 0.3f && aw->type == ActionWheelType::Actions;
  }));

  // 3) Stationary hold >= 380ms & release: emits cancel=true.
  d.finger(SDL_EVENT_FINGER_DOWN, 3, 0.945f, 0.24f);
  std::this_thread::sleep_for(std::chrono::milliseconds(400));
  auto holdUp = d.finger(SDL_EVENT_FINGER_UP, 3, 0.945f, 0.24f);
  EXPECT_TRUE(holdUp.any([](auto const& e) {
    auto aw = e.template ptr<ActionWheelEvent>();
    return aw && !aw->open && !aw->confirm && aw->cancel && aw->type == ActionWheelType::Actions;
  }));

  // 4) InventoryWheel button works identically with SinglePress mode too.
  auto invDown = d.finger(SDL_EVENT_FINGER_DOWN, 4, 0.50f, 0.24f);
  ASSERT_TRUE(invDown.any([](auto const& e) {
    auto aw = e.template ptr<ActionWheelEvent>();
    return aw && aw->open && aw->type == ActionWheelType::Inventory;
  }));
  d.finger(SDL_EVENT_FINGER_MOTION, 4, 0.55f, 0.24f);
  auto invUp = d.finger(SDL_EVENT_FINGER_UP, 4, 0.55f, 0.24f);
  EXPECT_TRUE(invUp.any([](auto const& e) {
    auto aw = e.template ptr<ActionWheelEvent>();
    return aw && aw->confirm && aw->type == ActionWheelType::Inventory && aw->direction[0] > 0.3f;
  }));
}

TEST(MobileControls, SavedPauseButtonMigratesEscapeToPauseToggleAndTargetWheelPassesThroughTouches) {
  Json savedCfg = JsonObject{{"touch", JsonObject{
    {"layout", "tablet"},
    {"tabletElements", JsonArray{
      JsonObject{
        {"id", "pause"},
        {"kind", "button"},
        {"enabled", true},
        {"position", JsonArray{0.055f, 0.33f}},
        {"action", jsonFromTouchAction(keyAction(Key::Escape))}
      }
    }}
  }}};
  auto elements = touchElementsFromConfig(savedCfg);
  auto pauseIt = std::find_if(elements.begin(), elements.end(), [](auto const& el) { return el.id == "pause"; });
  ASSERT_NE(elements.end(), pauseIt);
  EXPECT_EQ(MobileTouchActionKind::PauseToggle, pauseIt->action.kind);

  auto twIt = std::find_if(elements.begin(), elements.end(), [](auto const& el) {
    return el.id == "targetWheel" && el.kind == MobileTouchElementKind::TargetWheel;
  });
  ASSERT_NE(elements.end(), twIt);

  // Round-trip TargetWheel JSON and verify touches pass through TargetWheel to MainInterface.
  MobileTouchElement parsedTw = touchElementFromJson(jsonFromTouchElement(*twIt), MobileTouchElement{});
  EXPECT_EQ(MobileTouchElementKind::TargetWheel, parsedTw.kind);

  TouchDriver d;
  MobileTouchConfig cfg;
  applyTabletPresetConfig(cfg);
  EXPECT_FALSE(cfg.pauseOnInventory);
  EXPECT_TRUE(cfg.hideTopRightHud);
  d.adapter.setConfig(cfg);
  d.adapter.setElements({parsedTw});

  // Revamped layout also includes astrolabe, mmWheel, and targetWheel out of the box.
  auto revampedElements = defaultTouchElements(MobileTouchLayout::Revamped);
  EXPECT_TRUE(std::any_of(revampedElements.begin(), revampedElements.end(), [](auto const& el) { return el.id == "astrolabe"; }));
  EXPECT_TRUE(std::any_of(revampedElements.begin(), revampedElements.end(), [](auto const& el) { return el.id == "mmWheel"; }));
  EXPECT_TRUE(std::any_of(revampedElements.begin(), revampedElements.end(), [](auto const& el) { return el.id == "targetWheel"; }));

  // Multi-frame UiPointer tap on TargetWheel keeps exact medallion coordinates even when auto-aim is active.
  MobileCombatState lockState;
  lockState.inWorld = true;
  lockState.combatItemEquipped = true;
  lockState.hasLockTarget = true;
  lockState.targetScreenPos = {200.0f, 250.0f};
  d.adapter.setCombatState(lockState);
  bool hudTested = false;
  d.adapter.setHudHitTest([&](Vec2F const&) {
    hudTested = true;
    return true;
  });
  d.finger(SDL_EVENT_FINGER_DOWN, 1, parsedTw.position[0], parsedTw.position[1]);
  EXPECT_TRUE(hudTested);
  // Intermediate frame while finger is held must not hijack cursor away from HUD target.
  d.adapter.beginFrame();
  d.adapter.endFrame();
  List<InputEvent> midEvents;
  d.adapter.appendGeneratedEvents(midEvents);
  auto upEvents = d.finger(SDL_EVENT_FINGER_UP, 1, parsedTw.position[0], parsedTw.position[1]);
  EXPECT_TRUE(upEvents.any([&](auto const& e) {
    auto mu = e.template ptr<MouseButtonUpEvent>();
    return mu && mu->mouseButton == MouseButton::Left
        && std::abs(mu->mousePosition[0] - parsedTw.position[0] * 1000.0f) < 2.0f;
  }));

  // Cursor snap moves virtual cursor directly to requested game canvas coordinates.
  d.adapter.snapCursorToGamePos({520.0f, 260.0f});
  d.adapter.beginFrame();
  d.adapter.endFrame();
  List<InputEvent> snapEvents;
  d.adapter.appendGeneratedEvents(snapEvents);
  EXPECT_TRUE(snapEvents.any([](auto const& e) {
    auto mm = e.template ptr<MouseMoveEvent>();
    return mm && std::abs(mm->mousePosition[0] - 520.0f) < 1.5f
        && std::abs(mm->mousePosition[1] - 260.0f) < 1.5f;
  }));
}

TEST(MobileControls, ManipulatorWheelBuildingDirectPaintAndHapticsAndAutoAimRuntimeState) {
  TouchDriver d;
  MobileTouchConfig cfg;
  applyTabletPresetConfig(cfg);
  cfg.hapticsEnabled = true;
  cfg.hapticStrength = 1.2f;
  d.adapter.setConfig(cfg);
  d.adapter.setElements(defaultTouchElements(MobileTouchLayout::Tablet));

  int hapticCount = 0;
  int lastAmp = 0;
  d.adapter.setHapticHandler([&](int, int amp) {
    ++hapticCount;
    lastAmp = amp;
  });

  // 1) Auto-aim toggle works even when config.autoAimAssist starts false, and drives lock-on cursor.
  cfg.autoAimAssist = false;
  d.adapter.setConfig(cfg);
  EXPECT_FALSE(d.adapter.autoAimRuntimeActive());
  d.finger(SDL_EVENT_FINGER_DOWN, 1, 0.76f, 0.50f);
  d.finger(SDL_EVENT_FINGER_UP, 1, 0.76f, 0.50f);
  EXPECT_TRUE(d.adapter.autoAimRuntimeActive());
  EXPECT_GT(hapticCount, 0);
  EXPECT_GT(lastAmp, 150);

  MobileCombatState autoLockState;
  autoLockState.inWorld = true;
  autoLockState.combatItemEquipped = true;
  autoLockState.hasLockTarget = true;
  autoLockState.targetScreenPos = {640.0f, 300.0f};
  d.adapter.beginFrame();
  d.adapter.setCombatState(autoLockState);
  d.adapter.endFrame();
  List<InputEvent> lockEvs;
  d.adapter.appendGeneratedEvents(lockEvs);
  EXPECT_TRUE(lockEvs.any([](auto const& e) {
    auto mm = e.template ptr<MouseMoveEvent>();
    return mm && std::abs(mm->mousePosition[0] - 640.0f) < 5.0f;
  }));

  d.finger(SDL_EVENT_FINGER_DOWN, 1, 0.76f, 0.50f);
  d.finger(SDL_EVENT_FINGER_UP, 1, 0.76f, 0.50f);
  EXPECT_FALSE(d.adapter.autoAimRuntimeActive());

  // 2) ManipulatorWheel ("mmWheel" at 0.945, 0.14) dual-mode open & slide-confirm callback.
  bool sawOpen = false;
  bool sawConfirm = false;
  Vec2F confirmedDir;
  d.adapter.setManipulatorWheelHandler([&](bool open, bool confirm, bool cancel, Vec2F const& dir, Vec2F const&) {
    if (open && !confirm && !cancel)
      sawOpen = true;
    if (confirm && !cancel) {
      sawConfirm = true;
      confirmedDir = dir;
    }
  });
  d.finger(SDL_EVENT_FINGER_DOWN, 2, 0.945f, 0.14f);
  EXPECT_TRUE(sawOpen);
  d.finger(SDL_EVENT_FINGER_MOTION, 2, 0.945f, 0.06f);
  d.finger(SDL_EVENT_FINGER_UP, 2, 0.945f, 0.06f);
  EXPECT_TRUE(sawConfirm);
  EXPECT_GT(confirmedDir[1], 0.3f);

  // 3) Building item 1:1 direct paint places FG (Left) and switches live to BG (Right) even in left zone.
  MobileCombatState buildState;
  buildState.inWorld = true;
  buildState.buildingItemEquipped = true;
  buildState.buildPlaceBackground = false;
  d.adapter.setCombatState(buildState);
  bool interactCalled = false;
  d.adapter.setInteractTapHandler([&](Vec2F const&) {
    interactCalled = true;
    return true;
  });

  auto buildDown = d.finger(SDL_EVENT_FINGER_DOWN, 3, 0.35f, 0.40f);
  EXPECT_FALSE(interactCalled);
  EXPECT_TRUE(buildDown.any([](auto const& e) {
    auto md = e.template ptr<MouseButtonDownEvent>();
    return md && md->mouseButton == MouseButton::Left
        && std::abs(md->mousePosition[0] - 350.0f) < 1.5f
        && std::abs(md->mousePosition[1] - 200.0f) < 1.5f;
  }));

  // Live toggle FG -> BG switches held mouse button from Left to Right.
  buildState.buildPlaceBackground = true;
  d.adapter.beginFrame();
  d.adapter.setCombatState(buildState);
  d.adapter.endFrame();
  List<InputEvent> switchEvents;
  d.adapter.appendGeneratedEvents(switchEvents);
  EXPECT_TRUE(switchEvents.any([](auto const& e) {
    auto mu = e.template ptr<MouseButtonUpEvent>();
    return mu && mu->mouseButton == MouseButton::Left;
  }));
  EXPECT_TRUE(switchEvents.any([](auto const& e) {
    auto md = e.template ptr<MouseButtonDownEvent>();
    return md && md->mouseButton == MouseButton::Right;
  }));
  d.finger(SDL_EVENT_FINGER_UP, 3, 0.35f, 0.40f);
}
