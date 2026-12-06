#pragma once

#include "components/themes/lyra/LyraTheme.h"

class GfxRenderer;

// CatPose home: status line, a cover flow of the recent books (front Left/Right flip covers; one large cover in the
// middle, its neighbours beside it) with the focused book's reading progress, and a 2-column menu grid below.
// Every other screen keeps Lyra styling.
namespace CatPoseMetrics {
constexpr int kStatusRowH = 28;   // battery line
constexpr int kFlowTopPad = 4;
constexpr int kFlowHeaderH = 34;  // "Recent books" + "2 / 5"
constexpr int kFlowCoverH = 390;  // focused cover tile, selection padding included (2:3 cover inside)
constexpr int kFlowMetaH = 112;   // title, author, chapter bar + percentages, position dots
constexpr int kFlowTileH = kFlowTopPad + kFlowHeaderH + kFlowCoverH + kFlowMetaH;

constexpr ThemeMetrics values = [] {
  ThemeMetrics v = LyraMetrics::values;
  v.topPadding = 5;
  v.contentSidePadding = 16;
  v.homeTopPadding = kStatusRowH;
  v.homeCoverHeight = kFlowCoverH;
  v.homeCoverTileHeight = kFlowTileH;
  v.homeRecentBooksCount = 10;  // RecentBooksStore::MAX_RECENT_BOOKS
  v.homeMenuTopOffset = 0;
  v.homeCoverFlow = true;
  v.catPoseLayouts = true;
  v.menuRowHeight = 56;
  v.menuSpacing = 8;
  v.buttonHintsHeight = 32;
  // Lists and headers app-wide (CatPose design): 48px rows inset 10px, 14px text padding, 10px corners, the
  // selected row filled black, light-grey rules between rows, left-aligned titles.
  v.listRowHeight = 48;
  v.listRowGap = 0;
  v.listRowRadius = 10;
  v.listInset = 10;
  v.listSidePadding = 14;
  v.listSelectionStyle = 0;  // invert fill
  v.listSeparator = true;
  v.headerTitleAlign = 0;    // left
  v.headerUnderlineSize = 0;  // each screen draws its own rule under its sub-header (design)
  return v;
}();
}  // namespace CatPoseMetrics

class CatPoseTheme : public LyraTheme {
 public:
  void drawHomeHeader(const GfxRenderer& renderer, Rect rect, const char* title) const override;
  void drawRecentBookCover(GfxRenderer& renderer, Rect rect, const std::vector<RecentBook>& recentBooks,
                           const int selectorIndex, bool& coverRendered, bool& coverBufferStored, bool& bufferRestored,
                           std::function<bool()> storeCoverBuffer) const override;
  void drawButtonMenu(GfxRenderer& renderer, Rect rect, int buttonCount, int selectedIndex,
                      const std::function<std::string(int index)>& buttonLabel,
                      const std::function<UIIcon(int index)>& rowIcon) const override;
  int homeCoverThumbHeight(const GfxRenderer& renderer) const override;
  bool hasMenuHitTest() const override { return true; }
  int menuIndexAt(const GfxRenderer& renderer, Rect rect, int buttonCount, int x, int y) const override;

 private:
  // Book the cached cover buffer was drawn around; a new focus redraws the covers.
  mutable int lastLayoutFocus = -1;
};
