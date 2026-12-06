#pragma once

#include <GfxRenderer.h>

#include <algorithm>

// Small drawing pieces shared by the CatPose screen layouts (reader sheet, chapter list, library rows), so every
// progress bar on the device reads the same: a rounded outline with a solid fill.
namespace catpose {

// black=false draws the bar in white, for a bar inside a selected (black-filled) row.
inline void drawProgressBar(const GfxRenderer& renderer, int x, int y, int width, int height, int percent,
                            bool black = true) {
  if (width < 4 || height < 3) return;
  renderer.drawRoundedRect(x, y, width, height, 1, height / 2, black);
  const int fillW = (width - 2) * std::clamp(percent, 0, 100) / 100;
  if (fillW > 0) renderer.fillRect(x + 1, y + 1, fillW, height - 2, black);
}

// 1px light-grey rule (the design's #e3e3e3/#cccccc dividers).
inline void drawHairline(const GfxRenderer& renderer, int x, int y, int width) {
  if (width > 0) renderer.fillRectDither(x, y, width, 1, Color::LightGray);
}

// Solid rule (the design's 1.5-2px black dividers).
inline void drawRule(const GfxRenderer& renderer, int x, int y, int width, int thickness = 2) {
  if (width > 0) renderer.fillRect(x, y, width, thickness, true);
}

}  // namespace catpose
