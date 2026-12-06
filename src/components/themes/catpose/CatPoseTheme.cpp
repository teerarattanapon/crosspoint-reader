#include "CatPoseTheme.h"

#include <Bitmap.h>
#include <GfxRenderer.h>
#include <HalStorage.h>
#include <I18n.h>

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "RecentBooksStore.h"
#include "components/UITheme.h"
#include "components/icons/blocks.h"
#include "components/icons/book.h"
#include "components/icons/clock.h"
#include "components/icons/cover.h"
#include "components/icons/folder.h"
#include "components/icons/library.h"
#include "components/icons/recent.h"
#include "components/icons/settings2.h"
#include "components/icons/transfer.h"
#include "fontIds.h"

namespace {
constexpr int hPaddingInSelection = 6;
constexpr int cornerRadius = 6;
constexpr int kMenuIconSize = 32;
constexpr int kMenuCols = 2;
constexpr int kSideGap = 10;       // focused cover to a neighbour
constexpr int kSideEdge = 4;       // neighbour to the screen edge
constexpr int kFocusRing = 3;      // selection ring, drawn in the focused tile's padding
constexpr int kProgressBarH = 8;
constexpr int kProgressInset = 24;
constexpr int kDot = 8;
constexpr int kDotFocusW = 20;
constexpr int kDotGap = 8;

const uint8_t* catPoseIcon(const UIIcon icon) {
  switch (icon) {
    case UIIcon::Folder:
      return FolderIcon;
    case UIIcon::Book:
      return BookIcon;
    case UIIcon::Transfer:
      return TransferIcon;
    case UIIcon::Settings:
      return Settings2Icon;
    case UIIcon::Library:
      return LibraryIcon;
    case UIIcon::Recent:
      return RecentIcon;
    case UIIcon::Plugins:
    case UIIcon::Blocks:
      return BlocksIcon;
    default:
      return nullptr;
  }
}

// A cover tile is the 2:3 cover plus hPaddingInSelection on every side.
int tileWidthForHeight(const int tileH) { return (tileH - 2 * hPaddingInSelection) * 2 / 3 + 2 * hPaddingInSelection; }
int tileHeightForWidth(const int tileW) { return (tileW - 2 * hPaddingInSelection) * 3 / 2 + 2 * hPaddingInSelection; }

void drawCoverCell(GfxRenderer& renderer, const RecentBook& book, const int tileX, const int tileY, const int tileW,
                   const int tileH, const int thumbHeight) {
  const int innerX = tileX + hPaddingInSelection;
  const int innerY = tileY + hPaddingInSelection;
  const int innerW = tileW - 2 * hPaddingInSelection;
  const int innerH = tileH - 2 * hPaddingInSelection;

  // White fill so letterboxing / empty covers are not black.
  renderer.fillRect(innerX, innerY, innerW, innerH, false);

  bool hasCover = false;
  if (!book.coverBmpPath.empty()) {
    const std::string coverBmpPath = UITheme::getCoverThumbPath(book.coverBmpPath, thumbHeight);
    HalFile file;
    if (Storage.openFileForRead("HOME", coverBmpPath, file)) {
      Bitmap bitmap(file);
      if (bitmap.parseHeaders() == BmpReaderError::Ok) {
        // Fit inside the cell and center it (white letterbox, no crop).
        const int bmpW = bitmap.getWidth();
        const int bmpH = bitmap.getHeight();
        const float scale = std::min(static_cast<float>(innerW) / static_cast<float>(bmpW),
                                     static_cast<float>(innerH) / static_cast<float>(bmpH));
        const int drawW = std::max(1, static_cast<int>(static_cast<float>(bmpW) * scale + 0.5f));
        const int drawH = std::max(1, static_cast<int>(static_cast<float>(bmpH) * scale + 0.5f));
        renderer.drawBitmap(bitmap, innerX + (innerW - drawW) / 2, innerY + (innerH - drawH) / 2, drawW, drawH);
        hasCover = true;
      }
      file.close();
    }
  }

  if (!hasCover) {
    constexpr int kIcon = 32;
    renderer.drawIcon(CoverIcon, innerX + (innerW - kIcon) / 2, innerY + (innerH - kIcon) / 2, kIcon);
  }
  // Hairline frame so white covers keep an edge on the white page.
  renderer.drawRect(innerX - 1, innerY - 1, innerW + 2, innerH + 2, true);
}

void drawCenteredLine(const GfxRenderer& renderer, const int fontId, const char* text, const int left, const int width,
                      const int y, const EpdFontFamily::Style style = EpdFontFamily::REGULAR) {
  const auto fitted = renderer.truncatedText(fontId, text, width, style);
  const int w = renderer.getTextWidth(fontId, fitted.c_str(), style);
  renderer.drawText(fontId, left + (width - w) / 2, y, fitted.c_str(), true, style);
}

// Title, author and (when the reader has recorded it) chapter progress of the focused book, then the position dots.
void drawFocusMeta(GfxRenderer& renderer, const RecentBook& book, const int left, const int width, const int top,
                   const int dotsY, const int count, const int focus) {
  int y = top;
  drawCenteredLine(renderer, UI_12_FONT_ID, book.title.c_str(), left, width, y, EpdFontFamily::BOLD);
  y += renderer.getLineHeight(UI_12_FONT_ID);
  if (!book.author.empty()) drawCenteredLine(renderer, SMALL_FONT_ID, book.author.c_str(), left, width, y);
  y += renderer.getLineHeight(SMALL_FONT_ID) + 6;

  if (book.chapterPercent >= 0) {
    const int barX = left + kProgressInset;
    const int barW = std::max(1, width - 2 * kProgressInset);
    renderer.drawRect(barX, y, barW, kProgressBarH, true);
    const int fillW = barW * std::clamp(static_cast<int>(book.chapterPercent), 0, 100) / 100;
    if (fillW > 0) renderer.fillRect(barX, y, fillW, kProgressBarH, true);
    y += kProgressBarH + 4;

    char text[48];
    snprintf(text, sizeof(text), "%s %d%%", tr(STR_HOME_CHAPTER_PROGRESS), book.chapterPercent);
    renderer.drawText(SMALL_FONT_ID, barX, y, text, true);
    if (book.bookPercent >= 0) {
      snprintf(text, sizeof(text), "%s %d%%", tr(STR_HOME_BOOK_PROGRESS), book.bookPercent);
      renderer.drawText(SMALL_FONT_ID, barX + barW - renderer.getTextWidth(SMALL_FONT_ID, text), y, text, true);
    }
  }

  if (count > 1) {
    const int dotsW = (count - 1) * (kDot + kDotGap) + kDotFocusW;
    int x = left + (width - dotsW) / 2;
    for (int i = 0; i < count; i++) {
      if (i == focus) {
        renderer.fillRoundedRect(x, dotsY, kDotFocusW, kDot, kDot / 2, Color::Black);
        x += kDotFocusW + kDotGap;
      } else {
        renderer.drawRoundedRect(x, dotsY, kDot, kDot, 1, kDot / 2, true);
        x += kDot + kDotGap;
      }
    }
  }
}
}  // namespace

void CatPoseTheme::drawHomeHeader(const GfxRenderer& renderer, const Rect rect, const char* /*title*/) const {
  // Only the status line (battery / clock): the cover flow below takes the rest of the screen.
  const int statusH = CatPoseMetrics::values.batteryBarHeight + CatPoseMetrics::values.topPadding;
  LyraTheme::drawHeader(renderer, Rect{rect.x, rect.y, rect.width, statusH}, nullptr, nullptr, false);
}

int CatPoseTheme::homeCoverThumbHeight(const GfxRenderer& /*renderer*/) const {
  // Thumbs are generated for the focused cover; the neighbours are scaled down from the same file.
  return CatPoseMetrics::kFlowCoverH - 2 * hPaddingInSelection;
}

void CatPoseTheme::drawRecentBookCover(GfxRenderer& renderer, const Rect rect,
                                       const std::vector<RecentBook>& recentBooks, const int selectorIndex,
                                       bool& coverRendered, bool& coverBufferStored, bool& bufferRestored,
                                       std::function<bool()> storeCoverBuffer) const {
  const int pad = CatPoseMetrics::values.contentSidePadding;
  const int innerLeft = rect.x + pad;
  const int innerWidth = rect.width - 2 * pad;
  const int n = std::min(static_cast<int>(recentBooks.size()), CatPoseMetrics::values.homeRecentBooksCount);
  const int headerY = rect.y + CatPoseMetrics::kFlowTopPad;
  const int headerH = CatPoseMetrics::kFlowHeaderH;
  const int coverTop = headerY + headerH;
  const int coverH = CatPoseMetrics::kFlowCoverH;

  if (n == 0) {
    renderer.drawText(UI_12_FONT_ID, innerLeft, coverTop + 20, tr(STR_NO_OPEN_BOOK), true);
    coverRendered = false;
    coverBufferStored = false;
    return;
  }

  // The flow keeps its last focus while the selection is in the menu below.
  int focus = lastLayoutFocus >= 0 ? std::min(lastLayoutFocus, n - 1) : 0;
  if (selectorIndex >= 0 && selectorIndex < n) focus = selectorIndex;

  const int centerW = tileWidthForHeight(coverH);
  const int centerX = rect.x + (rect.width - centerW) / 2;
  const int sideW = std::min(centerW * 2 / 3, centerX - (rect.x + kSideEdge) - kSideGap);
  const int sideH = tileHeightForWidth(sideW);
  const int sideY = coverTop + (coverH - sideH) / 2;
  // Two books: the other one sits on the right only, so it is not drawn twice.
  const int prev = n > 2 ? (focus + n - 1) % n : -1;
  const int next = n > 1 ? (focus + 1) % n : -1;

  // Decode the BMPs only when the cache is missing or was drawn for another focus; the selection ring and the
  // meta text are overlaid on every frame.
  if (!coverRendered || !bufferRestored || focus != lastLayoutFocus) {
    renderer.fillRect(rect.x, rect.y, rect.width, rect.height, false);

    constexpr int kRecentIconSize = 32;
    renderer.drawIcon(ClockIcon, innerLeft, headerY + (headerH - kRecentIconSize) / 2, kRecentIconSize);
    const int headerTextY = headerY + (headerH - renderer.getLineHeight(UI_12_FONT_ID)) / 2;
    renderer.drawText(UI_12_FONT_ID, innerLeft + kRecentIconSize + 4, headerTextY, tr(STR_MENU_RECENT_BOOKS), true);
    char counter[16];
    snprintf(counter, sizeof(counter), "%d / %d", focus + 1, n);
    renderer.drawText(UI_12_FONT_ID, innerLeft + innerWidth - renderer.getTextWidth(UI_12_FONT_ID, counter),
                      headerTextY, counter, true);

    const int thumbH = homeCoverThumbHeight(renderer);
    if (sideW > 2 * hPaddingInSelection) {
      if (prev >= 0) drawCoverCell(renderer, recentBooks[prev], centerX - kSideGap - sideW, sideY, sideW, sideH, thumbH);
      if (next >= 0) drawCoverCell(renderer, recentBooks[next], centerX + centerW + kSideGap, sideY, sideW, sideH, thumbH);
    }
    drawCoverCell(renderer, recentBooks[focus], centerX, coverTop, centerW, coverH, thumbH);

    lastLayoutFocus = focus;
    coverBufferStored = storeCoverBuffer && storeCoverBuffer();
    coverRendered = coverBufferStored;
  }

  if (selectorIndex == focus) renderer.drawRect(centerX, coverTop, centerW, coverH, kFocusRing, true);

  const int dotsY = coverTop + coverH + CatPoseMetrics::kFlowMetaH - kDot - 4;
  drawFocusMeta(renderer, recentBooks[focus], innerLeft, innerWidth, coverTop + coverH + 6, dotsY, n, focus);
}

namespace {
// One source for the home menu grid, shared by drawing and touch hit-testing so taps land on the tile drawn there.
struct MenuGrid {
  int left, top, tileW, rowH, gap;
  int tileX(const int i) const { return left + (i % kMenuCols) * (tileW + gap); }
  int tileY(const int i) const { return top + (i / kMenuCols) * (rowH + gap); }
};

MenuGrid menuGrid(const Rect rect, const int buttonCount) {
  const int pad = CatPoseMetrics::values.contentSidePadding;
  const int gap = CatPoseMetrics::values.menuSpacing;
  const int rows = (buttonCount + kMenuCols - 1) / kMenuCols;
  const int available = std::max(1, rect.height - 8);
  const int maxRowH = rows > 0 ? (available - (rows - 1) * gap) / rows : CatPoseMetrics::values.menuRowHeight;
  const int rowH = std::min(CatPoseMetrics::values.menuRowHeight, std::max(56, maxRowH));
  const int innerW = rect.width - 2 * pad;
  return MenuGrid{rect.x + pad, rect.y + 8, (innerW - gap) / kMenuCols, rowH, gap};
}
}  // namespace

int CatPoseTheme::menuIndexAt(const GfxRenderer& /*renderer*/, const Rect rect, const int buttonCount, const int x,
                              const int y) const {
  const MenuGrid g = menuGrid(rect, buttonCount);
  // The gap between tiles goes to the nearer tile, so a finger landing between two never does nothing.
  for (int i = 0; i < buttonCount; ++i) {
    const int tx = g.tileX(i) - g.gap / 2;
    const int ty = g.tileY(i) - g.gap / 2;
    if (x >= tx && x < tx + g.tileW + g.gap && y >= ty && y < ty + g.rowH + g.gap) return i;
  }
  return -1;
}

void CatPoseTheme::drawButtonMenu(GfxRenderer& renderer, const Rect rect, const int buttonCount,
                                  const int selectedIndex, const std::function<std::string(int index)>& buttonLabel,
                                  const std::function<UIIcon(int index)>& rowIcon) const {
  const int pad = CatPoseMetrics::values.contentSidePadding;
  const MenuGrid g = menuGrid(rect, buttonCount);
  const int rowH = g.rowH;
  const int tileW = g.tileW;

  renderer.drawLine(rect.x + pad, rect.y, rect.x + rect.width - pad - 1, rect.y, 1, true);

  for (int i = 0; i < buttonCount; ++i) {
    const int tileX = g.tileX(i);
    const int tileY = g.tileY(i);

    if (selectedIndex == i) {
      renderer.fillRoundedRect(tileX, tileY, tileW, rowH, cornerRadius, Color::LightGray);
    }
    renderer.drawRoundedRect(tileX, tileY, tileW, rowH, 1, cornerRadius, true);

    int textX = tileX + 12;
    if (rowIcon) {
      if (const uint8_t* bmp = catPoseIcon(rowIcon(i))) {
        renderer.drawIcon(bmp, textX, tileY + (rowH - kMenuIconSize) / 2, kMenuIconSize);
        textX += kMenuIconSize + 10;
      }
    }

    const char* chevron = ">";
    const int chevW = renderer.getTextWidth(UI_12_FONT_ID, chevron);
    const int lineH = renderer.getLineHeight(UI_12_FONT_ID);
    const int labelMaxW = tileX + tileW - chevW - 20 - textX;
    const auto label = renderer.truncatedText(UI_12_FONT_ID, buttonLabel(i).c_str(), labelMaxW, EpdFontFamily::BOLD);
    renderer.drawText(UI_12_FONT_ID, textX, tileY + (rowH - lineH) / 2, label.c_str(), true, EpdFontFamily::BOLD);
    renderer.drawText(UI_12_FONT_ID, tileX + tileW - chevW - 12, tileY + (rowH - lineH) / 2, chevron, true);
  }
}
