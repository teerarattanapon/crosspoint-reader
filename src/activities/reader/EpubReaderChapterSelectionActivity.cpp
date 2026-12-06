#include "EpubReaderChapterSelectionActivity.h"

#include <FontCacheManager.h>
#include <GfxRenderer.h>
#include <FreeInkUIIcon.h>
#include <I18n.h>

#include <algorithm>
#include <cstdio>
#include <string>

#include "MappedInputManager.h"
#include "components/UIScale.h"
#include "components/UITheme.h"
#include "components/icons/catposeIcons.h"
#include "components/themes/catpose/CatPoseDraw.h"
#include "components/themes/catpose/CatPoseListRows.h"
#include "fontIds.h"

namespace fui = freeink::ui;

EpubReaderChapterSelectionActivity::EpubReaderChapterSelectionActivity(GfxRenderer& renderer,
                                                                       MappedInputManager& mappedInput,
                                                                       const std::shared_ptr<Epub>& epub,
                                                                       const int currentTocIndex,
                                                                       const int bookPercent, const int chapterPage,
                                                                       const int chapterPages)
    : UiListActivity("EpubReaderChapterSelection", renderer, mappedInput),
      epub(epub),
      currentTocIndex(currentTocIndex),
      bookPercent(bookPercent),
      chapterPage(chapterPage),
      chapterPages(chapterPages) {}

bool EpubReaderChapterSelectionActivity::catPose() const {
  return UITheme::getInstance().getMetrics().catPoseLayouts;
}

// Book title + "x% of the book read" under the title, then a 2px rule.
int EpubReaderChapterSelectionActivity::subHeaderHeight() const {
  return catPose() ? renderer.getLineHeight(SMALL_FONT_ID) + 14 : 0;
}

// "Finished" legend + "Chapter n of m - page a/b" above the button hints.
int EpubReaderChapterSelectionActivity::footNoteHeight() const {
  return catPose() ? renderer.getLineHeight(SMALL_FONT_ID) + 12 : 0;
}

void EpubReaderChapterSelectionActivity::onEnter() {
  UiListActivity::onEnter();

  // The reader underneath pins its page-render glyph arenas while this
  // overlay is up. clearCache() is heap-adaptive: below the retention floor
  // it frees them (the next page render's PrewarmScope rebuilds them at
  // normal page-turn cost), giving this list room to keep every row's
  // fallback glyphs resident — otherwise each repaint re-reads the visible
  // rows' glyphs from SD.
  if (auto* fcm = renderer.getFontCacheManager()) {
    fcm->clearCache();
  }

  if (!epub) {
    return;
  }

  // Start with the current chapter at the top of the viewport; the first
  // screen build pulls the viewport to it (ListNav follow-on-build) and
  // materializes the row window there (refreshTocWindow in buildScreen).
  nav.selected = currentTocIndex;
}

// Materialize the ListItem/label window starting at `start` (clamped). TOC
// entries are SD LUT reads (getTocItem), so this runs only when the viewport
// leaves the current window. Finishes with a batch prewarm of the window's
// CJK fallback glyphs -- one bounded SD pass per list page; repaints inside
// the window stay RAM-only.
void EpubReaderChapterSelectionActivity::refreshTocWindow(const int start) {
  const int total = listCount();
  int clamped = start;
  if (clamped > total - TOC_WINDOW) clamped = total - TOC_WINDOW;
  if (clamped < 0) clamped = 0;
  if (clamped == windowStart) return;

  windowCount = total - clamped < TOC_WINDOW ? total - clamped : TOC_WINDOW;
  for (int i = 0; i < windowCount; i++) {
    const auto tocItem = epub->getTocItem(clamped + i);
    const bool marks = catPose();
    std::string indent(tocItem.level > 0 ? (tocItem.level - 1) * (marks ? 4 : 2) : 0, ' ');
    windowLabels[i] = indent + tocItem.title;
    fui::ListItem item;
    item.label = windowLabels[i].c_str();
    item.actionValue = static_cast<int16_t>(clamped + i);
    if (marks) {
      // Read chapters get a tick, the current one a play mark (plus its page and a progress line), the rest a
      // blank of the same width so every title starts in one column.
      const int index = clamped + i;
      item.icon = fui::bitmapFromIcon(index < currentTocIndex    ? icon_cp_check_24
                                      : index == currentTocIndex ? icon_cp_play_24
                                                                 : icon_cp_blank_24);
      if (index == currentTocIndex) {
        item.bold = true;
        if (chapterPages > 0) {
          item.value = currentValue;
          item.subtitle = " ";  // reserves the line drawCurrentChapterProgress fills
        }
      }
    }
    windowItems[i] = item;
  }
  windowStart = clamped;

  struct PrewarmCtx {
    const std::string* labels;
    int count;
  } prewarmCtx{windowLabels, windowCount};
  renderer.prewarmFallbackText(
      uiScaleSpec().bodyFontId,
      [](const void* ctx, uint32_t i) -> const char* {
        const auto* c = static_cast<const PrewarmCtx*>(ctx);
        return i < static_cast<uint32_t>(c->count) ? c->labels[i].c_str() : nullptr;
      },
      &prewarmCtx, static_cast<uint32_t>(windowCount));
}

void EpubReaderChapterSelectionActivity::activateIndex(const int index) {
  if (index < 0 || index >= listCount()) {
    return;
  }
  // The activated row leaves this screen (finish); a lingering flash would gray
  // an unrelated element on the next render.
  app.clearTapFlash();
  nav.selected = index;
  const auto tocItem = epub->getTocItem(index);
  if (tocItem.spineIndex == -1) {
    ActivityResult result;
    result.isCancelled = true;
    setResult(std::move(result));
    finish();
  } else {
    setResult(ChapterResult{tocItem.spineIndex, tocItem.anchor});
    finish();
  }
}

bool EpubReaderChapterSelectionActivity::handleButtons() {
  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    ActivityResult result;
    result.isCancelled = true;
    setResult(std::move(result));
    finish();
    return true;
  }

  if (!epub) {
    return true;
  }

  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    activateIndex(nav.selected);
    return true;
  }

  return false;
}

void EpubReaderChapterSelectionActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const Rect safe = UITheme::getInstance().getScreenSafeArea(renderer, true, false);
  // Content: the safe area minus the header band drawChrome paints the title in.
  screen.setContentMarginFromScreen(fui::Insets{
      static_cast<int16_t>(safe.y + metrics.topPadding + metrics.headerHeight + subHeaderHeight()),
      static_cast<int16_t>(renderer.getScreenWidth() - (safe.x + safe.width)),
      static_cast<int16_t>(renderer.getScreenHeight() - (safe.y + safe.height) + footNoteHeight()),
      static_cast<int16_t>(safe.x)});
  screen.spacer(static_cast<int16_t>(catPose() ? 4 : metrics.verticalSpacing));
  if (catPose() && chapterPages > 0) {
    snprintf(currentValue, sizeof(currentValue), "%s %d/%d", tr(STR_MENU_PAGE), chapterPage, chapterPages);
  }

  if (!epub) {
    return;
  }
  if (listCount() == 0) {
    screen.centeredText(tr(STR_NO_CHAPTERS), screen.theme().bodyText);
    return;
  }

  fui::ListProps props;
  props.count = static_cast<uint16_t>(listCount());
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;  // physical buttons stay in loop()
  syncListViewport(screen, props);
  // Materialize the row window for the final viewport (syncListViewport just
  // applied follow/clamping to nav.top) and hand list() the window with its
  // absolute base index.
  refreshTocWindow(nav.top);
  props.items = windowItems;
  props.itemsWindowFirst = static_cast<uint16_t>(windowStart);
  const fui::Rect listRect = screen.body();
  screen.list(props);
  if (catPose() && chapterPages > 0) drawCurrentChapterProgress(screen, props, listRect);
}

// The current chapter's row: a 3px frame (unless the selection already fills it) and, on the line its blank
// subtitle reserved, a progress bar with "Reading x%" at its right. catpose::forEachDrawnRow finds the row.
void EpubReaderChapterSelectionActivity::drawCurrentChapterProgress(UiScreen& screen, const fui::ListProps& props,
                                                                    const fui::Rect& rect) const {
  catpose::forEachDrawnRow(screen.target(), props, rect,
                           [&](const int index, const fui::ListItem& item, const fui::Rect& row,
                               const fui::ListRowLayout& layout) {
    if (index != currentTocIndex) return;
    const bool selected = props.selectedIndex == index;
    if (!selected) renderer.drawRoundedRect(row.x, row.y, row.width, row.height, 3, std::max<int>(1, props.rowRadius), true);
    const int sidePad = props.sidePadding < 0 ? 8 : props.sidePadding;
    const int iconSize = item.icon ? (props.iconSize > 0 ? props.iconSize : item.icon.width) : 0;
    const int textX = row.x + sidePad + (iconSize > 0 ? iconSize + props.textGap : 0);
    const int textRight = row.x + row.width - sidePad;
    const int contentTop = row.y + (row.height - layout.labelHeight - layout.subtitleHeight) / 2;
    const int lineY = std::max<int>(row.y, contentTop) + layout.labelHeight;
    const int lineH = layout.subtitleHeight;
    const int percent = std::clamp(chapterPage * 100 / std::max(1, chapterPages), 0, 100);
    char text[48];
    snprintf(text, sizeof(text), tr(STR_TOC_READING), percent);
    const int smallH = renderer.getLineHeight(SMALL_FONT_ID);
    const int textW = renderer.getTextWidth(SMALL_FONT_ID, text);
    renderer.drawText(SMALL_FONT_ID, textRight - textW, lineY + (lineH - smallH) / 2, text, !selected);
    const int barW = textRight - textW - 10 - textX;
    if (barW > 20) catpose::drawProgressBar(renderer, textX, lineY + (lineH - 6) / 2, barW, 6, percent, !selected);
  });
}

void EpubReaderChapterSelectionActivity::drawChrome() {
  const Rect header = UITheme::getInstance().getHeaderRect(renderer, true, false);
  GUI.drawHeader(renderer, header, tr(STR_SELECT_CHAPTER));
  if (!catPose()) return;
  // Sub-header: book title left, book percent right, 2px rule below (design).
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int x = header.x + metrics.headerSidePadding;
  const int w = header.width - 2 * metrics.headerSidePadding;
  const int y = header.y + header.height;
  char right[64] = {};
  if (bookPercent >= 0) snprintf(right, sizeof(right), tr(STR_TOC_BOOK_READ), bookPercent);
  const int rightW = right[0] ? renderer.getTextWidth(SMALL_FONT_ID, right) : 0;
  if (rightW > 0) renderer.drawText(SMALL_FONT_ID, x + w - rightW, y, right, true);
  if (epub) {
    const auto name = renderer.truncatedText(SMALL_FONT_ID, epub->getTitle().c_str(), std::max(0, w - rightW - 12));
    renderer.drawText(SMALL_FONT_ID, x, y, name.c_str(), true);
  }
  catpose::drawRule(renderer, header.x, y + renderer.getLineHeight(SMALL_FONT_ID) + 10, header.width, 2);
}

void EpubReaderChapterSelectionActivity::drawFooter() {
  if (catPose()) {
    // Legend + position line above the hints, a hairline over it.
    const Rect safe = UITheme::getInstance().getScreenSafeArea(renderer, true, false);
    const auto& metrics = UITheme::getInstance().getMetrics();
    const int x = safe.x + metrics.headerSidePadding;
    const int w = safe.width - 2 * metrics.headerSidePadding;
    const int top = safe.y + safe.height - footNoteHeight();
    catpose::drawHairline(renderer, safe.x, top, safe.width);
    const int y = top + 6;
    const int lineH = renderer.getLineHeight(SMALL_FONT_ID);
    // Tick drawn with lines (the icon set's glyphs are list-sized).
    const int cy = y + lineH / 2;
    renderer.drawLine(x, cy, x + 4, cy + 4, 2, true);
    renderer.drawLine(x + 4, cy + 4, x + 12, cy - 5, 2, true);
    renderer.drawText(SMALL_FONT_ID, x + 18, y, tr(STR_TOC_FINISHED), true);
    const int total = listCount();
    if (total > 0) {
      const auto& n = nav;
      const int perPage = std::max(1, n.pageRows());
      char pos[80];
      snprintf(pos, sizeof(pos), tr(STR_TOC_POSITION), n.selected + 1, total, n.top / perPage + 1,
               (total + perPage - 1) / perPage);
      renderer.drawText(SMALL_FONT_ID, x + w - renderer.getTextWidth(SMALL_FONT_ID, pos), y, pos, true);
    }
    const auto labels =
        mappedInput.mapLabels(tr(STR_BACK), tr(STR_GO_TO_CHAPTER), tr(STR_DIR_UP), tr(STR_DIR_DOWN));
    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
    return;
  }
  UiListActivity::drawFooter();
}
