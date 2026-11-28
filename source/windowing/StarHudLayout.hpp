#pragma once

#include "StarJson.hpp"
#include "StarVector.hpp"

#include <algorithm>
#include <cmath>

namespace Star {

// Leave room for the top-left player portrait/bars (154u) and, when visible,
// the top-right corner buttons (88u) so the hotbar stays flush at the top edge
// without overlapping corner HUD widgets or dropping into the gameplay view.
inline float mobileHotbarScale(float windowWidth, float barWidth, bool topRightBarHidden = false) {
  if (barWidth <= 0)
    return 1.0f;
  float leftInset = 154.0f;
  float rightInset = topRightBarHidden ? 10.0f : 88.0f;
  float availW = std::max(120.0f, windowWidth - leftInset - rightInset);
  float scale = std::clamp(availW / barWidth, 0.45f, 1.0f);
  // Limit texture variants while a desktop window is dragged between sizes.
  return std::max(0.45f, std::floor(scale * 64.0f) / 64.0f);
}

inline Vec2I mobileHotbarOffset(float windowWidth, float fullBarWidth, bool topRightBarHidden = false) {
  float leftInset = 154.0f;
  float rightInset = topRightBarHidden ? 10.0f : 88.0f;
  float scale = mobileHotbarScale(windowWidth, fullBarWidth, topRightBarHidden);
  float scaledW = fullBarWidth * scale;
  float centeredLeft = (windowWidth - scaledW) * 0.5f;
  float maxLeft = std::max(leftInset, windowWidth - rightInset - scaledW);
  if (centeredLeft >= leftInset && centeredLeft <= maxLeft)
    return Vec2I{};
  float clampedLeft = std::clamp(centeredLeft, leftInset, maxLeft);
  return Vec2I{(int)std::lround(clampedLeft - centeredLeft), 0};
}

// Scale the asset-space layout before constructing widgets. Rendering and hit
// testing then use the same ordinary widget geometry, including item slots.
inline Json scaleHudLayout(Json const& value, float factor) {
  if (value.type() != Json::Type::Object)
    return value;
  JsonObject result;
  for (auto const& pair : value.toObject()) {
    auto const& key = pair.first;
    auto const& child = pair.second;
    bool image = key == "file" || key == "fileBody" || key == "fileHeader" || key == "fileFooter"
        || key == "base" || key == "hover" || key == "pressed" || key == "baseImageChecked"
        || key == "hoverImageChecked" || key == "backingImage" || key == "background" || key == "inner"
        || key == "begin" || key == "end";
    bool vector = key == "position" || key == "size" || key == "pressedOffset"
        || key == "actionBarSelectOffset" || key == "countMidAnchor";
    auto number = [](Json const& v) { return v.type() == Json::Type::Int || v.type() == Json::Type::Float; };
    if (image && child.type() == Json::Type::String && child.toString().beginsWith("/")) {
      result[key] = child.toString() + strf("?scalenearest={}", factor);
    } else if (vector && child.type() == Json::Type::Array && child.toArray().size() == 2
        && number(child.get(0)) && number(child.get(1))) {
      result[key] = JsonArray{(int)std::round(child.get(0).toFloat() * factor), (int)std::round(child.get(1).toFloat() * factor)};
    } else if (key == "itemScale" && number(child)) {
      result[key] = child.toFloat() * factor;
    } else if (key == "fontSize" && number(child)) {
      result[key] = std::max(1, (int)std::round(child.toFloat() * factor));
    } else {
      result[key] = scaleHudLayout(child, factor);
    }
  }
  return result;
}

}
