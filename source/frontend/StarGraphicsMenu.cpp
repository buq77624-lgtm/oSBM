#include "StarGraphicsMenu.hpp"
#include "StarRoot.hpp"
#include "StarAssets.hpp"
#include "StarConfiguration.hpp"
#include "StarGuiReader.hpp"
#include "StarListWidget.hpp"
#include "StarLabelWidget.hpp"
#include "StarSliderBar.hpp"
#include "StarButtonWidget.hpp"
#include "StarOrderedSet.hpp"
#include "StarJsonExtra.hpp"
#include "StarShadersMenu.hpp"
#include <algorithm>
#include <cmath>

namespace Star {

namespace {

template <typename ListType, typename DistFn>
size_t closestListIndex(ListType const& list, DistFn&& distFn) {
  if (list.empty())
    return 0;
  size_t bestIndex = 0;
  auto bestDist = distFn(list[0]);
  for (size_t i = 1; i < list.size(); ++i) {
    auto d = distFn(list[i]);
    if (d < bestDist) {
      bestDist = d;
      bestIndex = i;
    }
  }
  return bestIndex;
}

}

GraphicsMenu::GraphicsMenu(PaneManager* manager,UniverseClientPtr client)
  : m_paneManager(manager) {
  GuiReader reader;
  reader.registerCallback("cancel",
      [&](Widget*) {
        dismiss();
      });
  reader.registerCallback("accept",
      [&](Widget*) {
        apply();
        applyWindowSettings();
      });
  reader.registerCallback("resSlider", [=](Widget*) {
      if (m_resList.empty())
        return;
      size_t idx = clamp<size_t>(fetchChild<SliderBarWidget>("resSlider")->val(), 0, m_resList.size() - 1);
      Vec2U res = m_resList[idx];
      m_localChanges.set("fullscreenResolution", jsonFromVec2U(res));
#if STAR_SYSTEM_ANDROID || STAR_SYSTEM_IOS
      // On mobile the physical window always stays fullscreen, so the
      // resolution slider controls the logical render canvas directly.
      m_localChanges.set("fullscreen", true);
      m_localChanges.set("borderless", false);
      m_localChanges.set("maximized", false);
#endif
      syncGui();
    });
  reader.registerCallback("interfaceScaleSlider", [=](Widget*) {
      if (m_interfaceScaleList.empty())
        return;
      auto interfaceScaleSlider = fetchChild<SliderBarWidget>("interfaceScaleSlider");
      size_t idx = clamp<size_t>(interfaceScaleSlider->val(), 0, m_interfaceScaleList.size() - 1);
      float scale = m_interfaceScaleList[idx];
      m_localChanges.set("interfaceScale", scale);
      Root::singleton().configuration()->set("interfaceScale", scale);
      syncGui();
    });
  reader.registerCallback("zoomSlider", [=](Widget*) {
      if (m_zoomList.empty())
        return;
      auto zoomSlider = fetchChild<SliderBarWidget>("zoomSlider");
      size_t idx = clamp<size_t>(zoomSlider->val(), 0, m_zoomList.size() - 1);
      float zoom = m_zoomList[idx];
      m_localChanges.set("zoomLevel", zoom);
      Root::singleton().configuration()->set("zoomLevel", zoom);
      syncGui();
    });
  reader.registerCallback("cameraSpeedSlider", [=](Widget*) {
      if (m_cameraSpeedList.empty())
        return;
      auto cameraSpeedSlider = fetchChild<SliderBarWidget>("cameraSpeedSlider");
      size_t idx = clamp<size_t>(cameraSpeedSlider->val(), 0, m_cameraSpeedList.size() - 1);
      float speed = m_cameraSpeedList[idx];
      m_localChanges.set("cameraSpeedFactor", speed);
      Root::singleton().configuration()->set("cameraSpeedFactor", speed);
      syncGui();
    });
  reader.registerCallback("speechBubbleCheckbox", [=](Widget*) {
      auto button = fetchChild<ButtonWidget>("speechBubbleCheckbox");
      m_localChanges.set("speechBubbles", button->isChecked());
      Root::singleton().configuration()->set("speechBubbles", button->isChecked());
      syncGui();
    });
  reader.registerCallback("interactiveHighlightCheckbox", [=](Widget*) {
      auto button = fetchChild<ButtonWidget>("interactiveHighlightCheckbox");
      m_localChanges.set("interactiveHighlight", button->isChecked());
      Root::singleton().configuration()->set("interactiveHighlight", button->isChecked());
      syncGui();
    });
  reader.registerCallback("fullscreenCheckbox", [=](Widget*) {
      bool checked = fetchChild<ButtonWidget>("fullscreenCheckbox")->isChecked();
      m_localChanges.set("fullscreen", checked);
      if (checked)
        m_localChanges.set("borderless", !checked);
      syncGui();
    });
  reader.registerCallback("borderlessCheckbox", [=](Widget*) {
      bool checked = fetchChild<ButtonWidget>("borderlessCheckbox")->isChecked();
      m_localChanges.set("borderless", checked);
      if (checked)
        m_localChanges.set("fullscreen", !checked);
      syncGui();
    });
  reader.registerCallback("textureLimitCheckbox", [=](Widget*) {
      m_localChanges.set("limitTextureAtlasSize", fetchChild<ButtonWidget>("textureLimitCheckbox")->isChecked());
      syncGui();
    });
  reader.registerCallback("multiTextureCheckbox", [=](Widget*) {
      m_localChanges.set("useMultiTexturing", fetchChild<ButtonWidget>("multiTextureCheckbox")->isChecked());
      syncGui();
    });
  reader.registerCallback("antiAliasingCheckbox", [=](Widget*) {
    bool checked = fetchChild<ButtonWidget>("antiAliasingCheckbox")->isChecked();
    m_localChanges.set("antiAliasing", checked);
    Root::singleton().configuration()->set("antiAliasing", checked);
    syncGui();
  });
  reader.registerCallback("hardwareCursorCheckbox", [=](Widget*) {
    bool checked = fetchChild<ButtonWidget>("hardwareCursorCheckbox")->isChecked();
    m_localChanges.set("hardwareCursor", checked);
    Root::singleton().configuration()->set("hardwareCursor", checked);
    GuiContext::singleton().applicationController()->setCursorHardware(checked);
  });
  reader.registerCallback("monochromeCheckbox", [=](Widget*) {
      bool checked = fetchChild<ButtonWidget>("monochromeCheckbox")->isChecked();
      m_localChanges.set("monochromeLighting", checked);
      Root::singleton().configuration()->set("monochromeLighting", checked);
      syncGui();
    });
  reader.registerCallback("newLightingCheckbox", [=](Widget*) {
    bool checked = fetchChild<ButtonWidget>("newLightingCheckbox")->isChecked();
    m_localChanges.set("newLighting", checked);
    Root::singleton().configuration()->set("newLighting", checked);
    syncGui();
  });
  reader.registerCallback("hdrCheckbox", [=](Widget*) {
    bool checked = fetchChild<ButtonWidget>("hdrCheckbox")->isChecked();
    m_localChanges.set("hdr", checked);
    Root::singleton().configuration()->set("hdr", checked);
    syncGui();
  });
  reader.registerCallback("showShadersMenu", [=](Widget*) {
      displayShaders();
    });

  auto assets = Root::singleton().assets();

  auto config = assets->json("/interface/windowconfig/graphicsmenu.config");
  Json paneLayout = config.get("paneLayout");

  m_interfaceScaleList = jsonToFloatList(assets->json("/interface/windowconfig/graphicsmenu.config:interfaceScaleList"));
#if STAR_SYSTEM_ANDROID || STAR_SYSTEM_IOS
  {
    float maxSafeScale = std::max(2.0f, GuiContext::singleton().windowHeight() / 320.0f);
    List<float> filtered;
    for (float s : m_interfaceScaleList) {
      if (s <= 0.0f || s <= maxSafeScale + 0.15f)
        filtered.append(s);
    }
    if (!filtered.empty())
      m_interfaceScaleList = std::move(filtered);
  }
#endif
  m_resList = jsonToVec2UList(assets->json("/interface/windowconfig/graphicsmenu.config:resolutionList"));
  m_zoomList = jsonToFloatList(assets->json("/interface/windowconfig/graphicsmenu.config:zoomList"));
  m_cameraSpeedList = jsonToFloatList(assets->json("/interface/windowconfig/graphicsmenu.config:cameraSpeedList"));

  reader.construct(paneLayout, this);

  auto setSliderRange = [](SliderBarWidgetPtr const& slider, size_t count) {
    slider->setRange(0, count > 0 ? (int)count - 1 : 0, 1);
  };
  setSliderRange(fetchChild<SliderBarWidget>("interfaceScaleSlider"), m_interfaceScaleList.size());
  setSliderRange(fetchChild<SliderBarWidget>("resSlider"), m_resList.size());
  setSliderRange(fetchChild<SliderBarWidget>("zoomSlider"), m_zoomList.size());
  setSliderRange(fetchChild<SliderBarWidget>("cameraSpeedSlider"), m_cameraSpeedList.size());

  initConfig();
  syncGui();
  
  m_shadersMenu = make_shared<ShadersMenu>(assets->json(config.getString("shadersPanePath", "/interface/opensb/shaders/shaders.config")), client);
}

void GraphicsMenu::show() {
  Pane::show();
  initConfig();
  syncGui();
}

void GraphicsMenu::dismissed() {
  Pane::dismissed();
}

void GraphicsMenu::toggleFullscreen() {  
  bool fullscreen = m_localChanges.get("fullscreen").toBool();
  bool borderless = m_localChanges.get("borderless").toBool();

  m_localChanges.set("fullscreen", !(fullscreen || borderless));
  Root::singleton().configuration()->set("fullscreen", !(fullscreen || borderless));

  m_localChanges.set("borderless", false);
  Root::singleton().configuration()->set("borderless", false);

  applyWindowSettings();
  syncGui();
}

StringList const GraphicsMenu::ConfigKeys = {
  "fullscreenResolution",
  "interfaceScale",
  "zoomLevel",
  "cameraSpeedFactor",
  "speechBubbles",
  "interactiveHighlight",
  "fullscreen",
  "borderless",
  "limitTextureAtlasSize",
  "useMultiTexturing",
  "antiAliasing",
  "hardwareCursor",
  "monochromeLighting",
  "newLighting",
  "hdr"
};

void GraphicsMenu::initConfig() {
  auto configuration = Root::singleton().configuration();

  for (auto key : ConfigKeys) {
    m_localChanges.set(key, configuration->get(key));
  }
}

void GraphicsMenu::syncGui() {
  Vec2U res = m_localChanges.get("fullscreenResolution").isType(Json::Type::Array)
      ? jsonToVec2U(m_localChanges.get("fullscreenResolution"))
      : Vec2U{1280, 720};
  auto resSlider = fetchChild<SliderBarWidget>("resSlider");
  size_t resIndex = closestListIndex(m_resList, [&](Vec2U const& a) {
      return std::abs((int64_t)a[0] * (int64_t)a[1] - (int64_t)res[0] * (int64_t)res[1]);
    });
  resSlider->setVal((int)resIndex, false);
  fetchChild<LabelWidget>("resValueLabel")->setText(strf("{}x{}", res[0], res[1]));

  auto interfaceScaleSlider = fetchChild<SliderBarWidget>("interfaceScaleSlider");
  float interfaceScale = m_localChanges.get("interfaceScale").optFloat().value(0.0f);
  size_t scaleIndex = closestListIndex(m_interfaceScaleList, [&](float a) {
      return std::abs(a - interfaceScale);
    });
  interfaceScaleSlider->setVal((int)scaleIndex, false);
  fetchChild<LabelWidget>("interfaceScaleValueLabel")->setText(interfaceScale != 0.0f ? toString(interfaceScale) : "AUTO");

  auto zoomSlider = fetchChild<SliderBarWidget>("zoomSlider");
  float zoomLevel = m_localChanges.get("zoomLevel").optFloat().value(3.0f);
  size_t zoomIndex = closestListIndex(m_zoomList, [&](float a) {
      return std::abs(a - zoomLevel);
    });
  zoomSlider->setVal((int)zoomIndex, false);
  fetchChild<LabelWidget>("zoomValueLabel")->setText(strf("{}x", zoomLevel));

  auto cameraSpeedSlider = fetchChild<SliderBarWidget>("cameraSpeedSlider");
  float cameraSpeedFactor = m_localChanges.get("cameraSpeedFactor").optFloat().value(1.0f);
  size_t speedIndex = closestListIndex(m_cameraSpeedList, [&](float a) {
      return std::abs(a - cameraSpeedFactor);
    });
  cameraSpeedSlider->setVal((int)speedIndex, false);
  fetchChild<LabelWidget>("cameraSpeedValueLabel")->setText(strf("{}x", cameraSpeedFactor));

  fetchChild<ButtonWidget>("speechBubbleCheckbox")->setChecked(m_localChanges.get("speechBubbles").toBool());
  fetchChild<ButtonWidget>("interactiveHighlightCheckbox")->setChecked(m_localChanges.get("interactiveHighlight").toBool());
  fetchChild<ButtonWidget>("fullscreenCheckbox")->setChecked(m_localChanges.get("fullscreen").toBool());
  fetchChild<ButtonWidget>("borderlessCheckbox")->setChecked(m_localChanges.get("borderless").toBool());
  fetchChild<ButtonWidget>("textureLimitCheckbox")->setChecked(m_localChanges.get("limitTextureAtlasSize").toBool());
  fetchChild<ButtonWidget>("multiTextureCheckbox")->setChecked(m_localChanges.get("useMultiTexturing").optBool().value(true));
  fetchChild<ButtonWidget>("antiAliasingCheckbox")->setChecked(m_localChanges.get("antiAliasing").toBool());
  fetchChild<ButtonWidget>("monochromeCheckbox")->setChecked(m_localChanges.get("monochromeLighting").toBool());
  fetchChild<ButtonWidget>("newLightingCheckbox")->setChecked(m_localChanges.get("newLighting").optBool().value(true));
  fetchChild<ButtonWidget>("hardwareCursorCheckbox")->setChecked(m_localChanges.get("hardwareCursor").toBool());
  fetchChild<ButtonWidget>("hdrCheckbox")->setChecked(m_localChanges.get("hdr").optBool().value(true));
}

void GraphicsMenu::apply() {
  auto configuration = Root::singleton().configuration();
  for (auto p : m_localChanges) {
    configuration->set(p.first, p.second);
  }
}

void GraphicsMenu::displayShaders() {
  m_paneManager->displayPane(PaneLayer::ModalWindow, m_shadersMenu);
}

void GraphicsMenu::applyWindowSettings() {
  auto configuration = Root::singleton().configuration();
  auto appController = GuiContext::singleton().applicationController();
  if (configuration->get("fullscreen").toBool())
    appController->setFullscreenWindow(jsonToVec2U(configuration->get("fullscreenResolution")));
  else if (configuration->get("borderless").toBool())
    appController->setBorderlessWindow();
  else if (configuration->get("maximized").toBool())
    appController->setMaximizedWindow();
  else
    appController->setNormalWindow(jsonToVec2U(configuration->get("windowedResolution")));
}

}
