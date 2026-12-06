#include "EpubReaderMenuActivity.h"

#include <BlePageTurner.h>
#include <FreeInkUIIcon.h>
#include <GfxRenderer.h>
#include <HalFrontlight.h>
#include <I18n.h>

#include <algorithm>
#include <cstdio>

#include "CrossPointSettings.h"
#include "KOReaderCredentialStore.h"
#include "MappedInputManager.h"
#include "ReaderUtils.h"
#include "components/UITheme.h"
#include "components/icons/catposeIcons.h"
#include "components/icons/listIcons.h"
#include "components/themes/catpose/CatPoseDraw.h"
#include "fontIds.h"
#include "util/PluginEvents.h"
#include "util/SlideSwitch.h"

namespace fui = freeink::ui;

EpubReaderMenuActivity::EpubReaderMenuActivity(GfxRenderer& renderer, MappedInputManager& mappedInput,
                                               const std::string& title, const int currentPage, const int totalPages,
                                               const int bookProgressPercent, const uint8_t currentOrientation,
                                               const bool hasFootnotes, const bool hasBookmarks,
                                               const bool hasClippings, MenuAction& selectedAction)
    : UiListActivity("EpubReaderMenu", renderer, mappedInput),
      selectedAction(selectedAction),
      title(title),
      pendingOrientation(currentOrientation),
      currentPage(currentPage),
      totalPages(totalPages),
      bookProgressPercent(bookProgressPercent) {
  buildMenuItems(menuItems, hasFootnotes, hasBookmarks, hasClippings);
  buildMenuRowItems();
}

void EpubReaderMenuActivity::onEnter() {
  RenderLock lock;
  UiListActivity::onEnter();
  app.on(ACTION_CLOSE, &EpubReaderMenuActivity::closeActionTrampoline, this);
  for (size_t i = 0; i < menuItems.size(); ++i) {
    if (menuItems[i].action == selectedAction) {
      nav.reset(static_cast<int>(i));
      break;
    }
  }
}

void EpubReaderMenuActivity::onExit() {
  if (nav.selected >= 0 && nav.selected < static_cast<int>(menuItems.size())) {
    selectedAction = menuItems[nav.selected].action;
  }
  UiListActivity::onExit();
}

// Populates menuRowItems's labels/actionValue from menuItems. Called once
// here since menuItems (and thus which rows exist) never changes after
// construction; buildScreen() only touches the two rows with a live value.
void EpubReaderMenuActivity::buildMenuRowItems() {
  for (size_t i = 0; i < menuItems.size() && i < MAX_MENU_ITEMS; i++) {
    fui::ListItem item;
    item.label = I18N.get(menuItems[i].labelId);
    item.actionValue = static_cast<int16_t>(i);
    if (sheetMode()) {
      const freeink::Icon* icon = nullptr;
      switch (menuItems[i].action) {
        case MenuAction::SELECT_CHAPTER: icon = &icon_cp_list_24; break;
        case MenuAction::BOOKMARKS:
        case MenuAction::TOGGLE_BOOKMARK: icon = &icon_bookmark_24; break;
        case MenuAction::GO_TO_PERCENT: icon = &icon_cp_percent_24; break;
        case MenuAction::TEXT_SETTINGS: icon = &icon_cp_type_24; break;
        case MenuAction::ROTATE_SCREEN: icon = &icon_cp_rotate_24; break;
        case MenuAction::GO_HOME: icon = &icon_cp_home_24; break;
        case MenuAction::FOOTNOTES:
        case MenuAction::SAVE_CLIPPING:
        case MenuAction::VIEW_CLIPPINGS: icon = &icon_file_text_24; break;
        case MenuAction::NIGHT_MODE: icon = &icon_moon_24; break;
        case MenuAction::FRONTLIGHT: icon = &icon_sun_24; break;
        case MenuAction::BLUETOOTH: icon = &icon_bluetooth_24; break;
        case MenuAction::DICTIONARY: icon = &icon_book_24; break;
        case MenuAction::AUTO_PAGE_TURN: icon = &icon_book_open_24; break;
        case MenuAction::SCREENSHOT: icon = &icon_image_24; break;
        case MenuAction::DISPLAY_QR: icon = &icon_smartphone_24; break;
        case MenuAction::SYNC: icon = &icon_refresh_cw_24; break;
        case MenuAction::DELETE_CACHE: icon = &icon_trash_2_24; break;
      }
      if (icon) item.icon = fui::bitmapFromIcon(*icon);
      // The design's chevron on the row that opens another list.
      if (menuItems[i].action == MenuAction::SELECT_CHAPTER) item.value = ">";
    }
    menuRowItems[i] = item;
  }
}

bool EpubReaderMenuActivity::sheetMode() const { return UITheme::getInstance().getMetrics().catPoseLayouts; }

int EpubReaderMenuActivity::sheetHeaderHeight() const {
  return 16 + renderer.getLineHeight(UI_12_FONT_ID) + 6 + renderer.getLineHeight(SMALL_FONT_ID) + 12;
}

int EpubReaderMenuActivity::sheetTop() const {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int screenH = renderer.getScreenHeight();
  const int rowH = std::max(metrics.listRowHeight, 48);
  const int needed = kSheetBorder + sheetHeaderHeight() + 16 + static_cast<int>(menuItems.size()) * rowH +
                     metrics.buttonHintsHeight;
  // At most ~72% of the screen: the page stays visible above the sheet.
  return std::max(screenH - needed, screenH * 28 / 100);
}

void EpubReaderMenuActivity::clearFrame() {
  if (!sheetMode() || !keepBackdrop) {
    renderer.clearScreen();
    return;
  }
  const int top = sheetTop();
  renderer.fillRect(0, top, renderer.getScreenWidth(), renderer.getScreenHeight() - top, false);
}

void EpubReaderMenuActivity::buildMenuItems(std::vector<MenuItem>& items, const bool hasFootnotes,
                                            const bool hasBookmarks, const bool hasClippings) {
  items.clear();
  items.reserve(MAX_MENU_ITEMS);
  items.push_back({MenuAction::SELECT_CHAPTER, StrId::STR_SELECT_CHAPTER});
  if (hasFootnotes) {
    items.push_back({MenuAction::FOOTNOTES, StrId::STR_FOOTNOTES});
  }
  if (hasBookmarks) {
    items.push_back({MenuAction::BOOKMARKS, StrId::STR_BOOKMARKS});
  }
  items.push_back({MenuAction::TOGGLE_BOOKMARK, StrId::STR_TOGGLE_BOOKMARK});
  items.push_back({MenuAction::SAVE_CLIPPING, StrId::STR_SAVE_CLIPPING});
  if (hasClippings) {
    items.push_back({MenuAction::VIEW_CLIPPINGS, StrId::STR_VIEW_CLIPPINGS});
  }
  if (!slideSwitchOwns(CrossPointSettings::SLIDE_SWITCH_NIGHT_MODE)) {
    items.push_back({MenuAction::NIGHT_MODE, StrId::STR_NIGHT_MODE});
  }
  if (Frontlight.present() && !slideSwitchOwnsLight()) {
    items.push_back({MenuAction::FRONTLIGHT, StrId::STR_FRONTLIGHT});
  }
  if (bleturner::status().compiledIn && SETTINGS.ble.peerAddr[0] != '\0') {
    items.push_back({MenuAction::BLUETOOTH, StrId::STR_BT_PAGE_TURNER});
  }
  if (SETTINGS.dictionaryName[0] != '\0') {
    items.push_back({MenuAction::DICTIONARY, StrId::STR_LOOKUP});
  }
  items.push_back({MenuAction::ROTATE_SCREEN, StrId::STR_ORIENTATION});
  items.push_back({MenuAction::AUTO_PAGE_TURN, StrId::STR_AUTO_TURN_PAGES_PER_MIN});
  items.push_back({MenuAction::GO_TO_PERCENT, StrId::STR_GO_TO_PERCENT});
  items.push_back({MenuAction::SCREENSHOT, StrId::STR_SCREENSHOT_BUTTON});
  items.push_back({MenuAction::DISPLAY_QR, StrId::STR_DISPLAY_QR});
  items.push_back({MenuAction::GO_HOME, StrId::STR_GO_HOME_BUTTON});
  bool canSync = KOREADER_STORE.hasCredentials();
  for (size_t event = 0; !canSync && event < static_cast<size_t>(pluginevents::Event::COUNT); ++event) {
    canSync = pluginevents::anySubscriber(static_cast<pluginevents::Event>(event));
  }
  if (canSync) {
    items.push_back({MenuAction::SYNC, StrId::STR_SYNC_PROGRESS});
  }
  items.push_back({MenuAction::DELETE_CACHE, StrId::STR_DELETE_CACHE});
  items.push_back({MenuAction::TEXT_SETTINGS, StrId::STR_TEXT_SETTINGS});
}

void EpubReaderMenuActivity::toggleBluetooth() {
  SETTINGS.ble.enabled = SETTINGS.ble.enabled ? 0 : 1;
  if (!SETTINGS.ble.enabled) bleturner::switchOff();
  SETTINGS.saveToFile();
  // Enabling waits for the main-loop lifecycle's reader heap gates, then says in the status bar
  // whether a remote linked.
  if (SETTINGS.ble.enabled) bleturner::requestConnect();
}

void EpubReaderMenuActivity::closeActionTrampoline(const fui::ActionEvent& /*event*/, void* user) {
  auto* self = static_cast<EpubReaderMenuActivity*>(user);
  if (self->optionPopup.isActive()) return;
  self->app.clearTapFlash();
  self->closeCancelled();
}

void EpubReaderMenuActivity::closeCancelled() {
  ActivityResult result;
  result.isCancelled = true;
  result.data = MenuResult{-1, pendingOrientation, selectedPageTurnOption};
  setResult(std::move(result));
  finish();
}

bool EpubReaderMenuActivity::handleHomeGesture() {
  closeCancelled();
  return true;
}

void EpubReaderMenuActivity::activateIndex(const int index) {
  if (optionPopup.isActive()) return;
  // The activated row leaves this screen (popup or finish); a lingering flash
  // would gray an unrelated element on the next render.
  app.clearTapFlash();
  nav.selected = index;

  const auto selectedAction = menuItems[index].action;
  if (selectedAction == MenuAction::ROTATE_SCREEN) {
    optionPopup.show(StrId::STR_ORIENTATION, orientationLabels.data(), static_cast<int>(orientationLabels.size()),
                     pendingOrientation, [this](int idx) {
                       pendingOrientation = idx;
                       keepBackdrop = false;
                       // Rotate the menu immediately. Only the renderer turns;
                       // SETTINGS.orientation stays unchanged so the reader's
                       // result handler still detects the change and reflows.
                       ReaderUtils::applyOrientation(renderer, pendingOrientation);
                       app.setDevice(uiTarget.deviceContext());  // hit rects follow the new frame
                       requestUpdate(true);
                     });
    requestUpdate();
    return;
  }

  if (selectedAction == MenuAction::AUTO_PAGE_TURN) {
    optionPopup.show(I18N.get(StrId::STR_AUTO_TURN_PAGES_PER_MIN), pageTurnLabels.data(),
                     static_cast<int>(pageTurnLabels.size()), selectedPageTurnOption, [this](int idx) {
                       selectedPageTurnOption = idx;
                       requestUpdate();
                     });
    requestUpdate();
    return;
  }

  if (selectedAction == MenuAction::NIGHT_MODE) {
    SETTINGS.screenInverted = SETTINGS.screenInverted == 0 ? 1 : 0;
    SETTINGS.saveToFile();
    requestUpdate();
    return;
  }

  if (selectedAction == MenuAction::BLUETOOTH) {
    toggleBluetooth();
    requestUpdate();
    return;
  }

  if (selectedAction == MenuAction::FRONTLIGHT) {
    const bool lightOn = !Frontlight.isOn();
    Frontlight.setOn(lightOn);
    SETTINGS.frontlightOn = lightOn ? 1 : 0;
    SETTINGS.saveToFile();
    requestUpdate();
    return;
  }

  setResult(MenuResult{static_cast<int>(selectedAction), pendingOrientation, selectedPageTurnOption});
  finish();
}

bool EpubReaderMenuActivity::handleCustomInput() {
  return optionPopup.handleInput(mappedInput, [this] { requestUpdate(); });
}

bool EpubReaderMenuActivity::handleButtons() {
  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    closeCancelled();
    return true;
  }

  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    activateIndex(nav.selected);
    return true;
  }

  return false;
}

void EpubReaderMenuActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const Rect safe = UITheme::getInstance().getScreenSafeArea(renderer, true, false);
  const bool sheet = sheetMode();
  if (sheet) {
    // Rows below the sheet header (drawn in drawChrome), above the button hints.
    screen.setContentMarginFromScreen(fui::Insets{
        static_cast<int16_t>(sheetTop() + kSheetBorder + sheetHeaderHeight() + 8),
        static_cast<int16_t>(renderer.getScreenWidth() - (safe.x + safe.width) + 2),
        static_cast<int16_t>(renderer.getScreenHeight() - (safe.y + safe.height) + 8),
        static_cast<int16_t>(safe.x + 2)});
  } else {
  // Content: the safe area minus the header band GUI.drawHeader paints.
  screen.setContentMarginFromScreen(fui::Insets{
      static_cast<int16_t>(safe.y + metrics.topPadding + metrics.headerHeight),
      static_cast<int16_t>(renderer.getScreenWidth() - (safe.x + safe.width)),
      static_cast<int16_t>(renderer.getScreenHeight() - (safe.y + safe.height)), static_cast<int16_t>(safe.x)});

  // Progress summary where the old sub-header band sat.
  {
  std::string progressLine;
  if (totalPages > 0) {
    progressLine = std::string(tr(STR_CHAPTER_PREFIX)) + std::to_string(currentPage) + "/" +
                   std::to_string(totalPages) + std::string(tr(STR_PAGES_SEPARATOR));
  }
  progressLine += std::string(tr(STR_BOOK_PREFIX)) + std::to_string(bookProgressPercent) + "%";
  const fui::Rect band = screen.takeTop(static_cast<int16_t>(metrics.tabBarHeight));
  const int16_t pad = screen.theme().headerSidePadding;
  screen.target().text(band.inset(fui::Insets{0, pad, 0, pad}), progressLine.c_str(), screen.theme().smallText);
  }
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));
  }

  // menuRowItems's labels/actionValue were set once in the constructor (see
  // buildMenuRowItems()); only rows with live values need refreshing here.
  for (size_t i = 0; i < menuItems.size(); i++) {
    const auto action = menuItems[i].action;
    if (action == MenuAction::ROTATE_SCREEN) {
      menuRowItems[i].value = I18N.get(orientationLabels[pendingOrientation]);
    } else if (action == MenuAction::AUTO_PAGE_TURN) {
      menuRowItems[i].value = pageTurnLabels[selectedPageTurnOption];
    } else if (action == MenuAction::NIGHT_MODE) {
      GUI.setCheckboxRow(menuRowItems[i], SETTINGS.screenInverted);
    } else if (action == MenuAction::BLUETOOTH) {
      GUI.setCheckboxRow(menuRowItems[i], SETTINGS.ble.enabled);
    } else if (action == MenuAction::FRONTLIGHT) {
      GUI.setCheckboxRow(menuRowItems[i], Frontlight.isOn());
    }
  }

  fui::ListProps props;
  props.items = menuRowItems;
  props.count = static_cast<uint16_t>(menuItems.size());
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;  // physical buttons stay in loop()
  props.valueInset = 8;               // air between the value and the row edge
  // Label at the value's font size: both sides of the row read as one unit.
  // maxLines=2 also marks the style caller-owned (see textStyleUnset).
  if (!sheet) {
    props.labelText = screen.theme().smallText;
    props.labelText.maxLines = 2;
  }
  syncListViewport(screen, props);
  screen.list(props);
  if (sheet) {
    // The reader page still showing above the sheet: tapping it closes the menu.
    const fui::Rect backdrop{0, 0, static_cast<int16_t>(renderer.getScreenWidth()), static_cast<int16_t>(sheetTop())};
    screen.frame().hit(backdrop, ACTION_CLOSE, 0, fui::InputTouch);
  }
}

void EpubReaderMenuActivity::drawChrome() {
  if (sheetMode()) {
    const int screenW = renderer.getScreenWidth();
    const int screenH = renderer.getScreenHeight();
    const int top = sheetTop();
    renderer.drawRoundedRect(0, top, screenW, screenH - top, kSheetBorder, 18, true, true, false, false, true);

    const int x = 22;
    const int w = screenW - 2 * x;
    int y = top + 16;
    const auto heading = renderer.truncatedText(UI_12_FONT_ID, title.c_str(), w, EpdFontFamily::BOLD);
    renderer.drawText(UI_12_FONT_ID, x, y, heading.c_str(), true, EpdFontFamily::BOLD);
    y += renderer.getLineHeight(UI_12_FONT_ID) + 6;

    const int chapterPercent = totalPages > 0 ? std::clamp(currentPage * 100 / totalPages, 0, 100) : -1;
    char line[96];
    if (chapterPercent >= 0) {
      snprintf(line, sizeof(line), "%s %d/%d \xC2\xB7 %s %d%% \xC2\xB7 %s %d%%", tr(STR_MENU_PAGE), currentPage,
               totalPages, tr(STR_HOME_CHAPTER_PROGRESS), chapterPercent, tr(STR_HOME_BOOK_PROGRESS),
               bookProgressPercent);
    } else {
      snprintf(line, sizeof(line), "%s %d%%", tr(STR_HOME_BOOK_PROGRESS), bookProgressPercent);
    }
    const int lineH = renderer.getLineHeight(SMALL_FONT_ID);
    const int textW = renderer.getTextWidth(SMALL_FONT_ID, line);
    const int barW = w - textW - 10;
    if (barW >= 40) {
      catpose::drawProgressBar(renderer, x, y + (lineH - 8) / 2, barW, 8,
                               chapterPercent >= 0 ? chapterPercent : bookProgressPercent);
      renderer.drawText(SMALL_FONT_ID, x + w - textW, y, line, true);
    } else {
      renderer.drawText(SMALL_FONT_ID, x, y, line, true);
    }
    y += lineH + 12;
    catpose::drawHairline(renderer, kSheetBorder, y, screenW - 2 * kSheetBorder);
    return;
  }
  // Header via GUI.drawHeader (already FreeInkUI-themed) for the battery
  // indicator; the rest of the screen renders through the app.
  GUI.drawHeader(renderer, UITheme::getInstance().getHeaderRect(renderer, true, false), title.c_str());
}

void EpubReaderMenuActivity::drawFooter() {
  if (!sheetMode()) {
    UiListActivity::drawFooter();
    return;
  }
  const auto labels = mappedInput.mapLabels(tr(STR_CLOSE_MENU), tr(STR_SELECT), tr(STR_DIR_UP), tr(STR_DIR_DOWN));
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
}

void EpubReaderMenuActivity::render(RenderLock&& lock) {
  if (optionPopup.processRender(renderer, mappedInput)) {
    keepBackdrop = false;  // the popup painted over the page
    return;
  }

  UiListActivity::render(std::move(lock));
}
