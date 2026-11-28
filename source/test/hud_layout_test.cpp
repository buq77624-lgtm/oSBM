#include "../windowing/StarHudLayout.hpp"
#include "gtest/gtest.h"

using namespace Star;

TEST(HudLayoutTest, MobileHotbarFitsLargeUiScaleAndKeepsWidgetHitGeometry) {
  // FU on a 1000px viewport with 2x UI scale: the enlarged 450-unit
  // hotbar must clear both the 154-unit left portrait and 88-unit right buttons.
  float scale = mobileHotbarScale(1000.0f / 2.0f, 450.0f);
  EXPECT_NEAR(0.5625f, scale, 0.02f);
  EXPECT_LE(450.0f * scale + 154.0f + 88.0f, 500.0f);
  EXPECT_EQ(1.0f, mobileHotbarScale(1280.0f / 1.44f, 450.0f));
  EXPECT_EQ(1.0f, mobileHotbarScale(640.0f, 450.0f, true));
  auto layout = scaleHudLayout(JsonObject{
    {"paneLayout", JsonObject{{"slot", JsonObject{
      {"position", JsonArray{20, 10}}, {"size", JsonArray{25, 25}},
      {"itemScale", 1.25f}, {"backingImage", "/slot.png?scalenearest=1.25"},
      {"callback", "customBar1L"}}}}}, {"countMidAnchor", JsonArray{12, -8}}}, scale);
  EXPECT_EQ((int)std::round(20.0f * scale), layout.query("paneLayout.slot.position[0]").toInt());
  EXPECT_EQ((int)std::round(25.0f * scale), layout.query("paneLayout.slot.size[0]").toInt());
  EXPECT_NEAR(1.25f * scale, layout.queryFloat("paneLayout.slot.itemScale"), 0.001f);
  EXPECT_EQ("customBar1L", layout.queryString("paneLayout.slot.callback"));
}

TEST(HudLayoutTest, NarrowLayoutClearsCornerButtonsAtTopEdgeAndWideLayoutStaysCentered) {
  auto offset = mobileHotbarOffset(500, 450);
  EXPECT_EQ(0, offset[1]);
  float width = 450 * mobileHotbarScale(500, 450);
  float left = (500 - width) / 2 + offset[0];
  EXPECT_GE(left, 154);
  EXPECT_LE(left + width, 500 - 88);
  EXPECT_EQ(Vec2I(), mobileHotbarOffset(900, 450));
}
