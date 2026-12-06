#include "FileBrowserActivity.h"

#include <FsHelpers.h>
#include <GfxRenderer.h>
#include <HalStorage.h>
#include <I18n.h>
#include <Memory.h>
#include <Utf8.h>

#include <FreeInkUIIcon.h>

#include <algorithm>
#include <cstdio>
#include <functional>

#include "ClippingStore.h"
#include "CrossPointSettings.h"
#include "CrossPointState.h"
#include "MappedInputManager.h"
#include "RecentBooksStore.h"
#include "activities/util/ConfirmationActivity.h"
#include "activities/util/KeyboardEntryActivity.h"
#include "components/UITheme.h"
#include "components/UiAppHelpers.h"
#include "components/icons/catposeIcons.h"
#include "components/icons/listIcons.h"
#include "components/themes/catpose/CatPoseDraw.h"
#include "components/themes/catpose/CatPoseListRows.h"
#include "fontIds.h"
#include "util/BookCacheUtils.h"
#include "util/BookmarkUtil.h"

namespace fui = freeink::ui;

namespace {
constexpr unsigned long GO_HOME_MS = 1000;
constexpr size_t NAME_BUFFER_SIZE = 500;

std::string getBookCachePath(const std::string& path) {
  const char* prefix = nullptr;
  if (FsHelpers::hasReflowableBookExtension(path)) {
    prefix = "epub_";
  } else if (FsHelpers::hasXtcExtension(path)) {
    prefix = "xtc_";
  } else {
    return "";
  }
  return std::string("/.crosspoint/") + prefix + std::to_string(std::hash<std::string>{}(path));
}

bool moveStatePath(const std::string& oldPath, const std::string& newPath, bool& moved) {
  moved = false;
  if (oldPath.empty() || !Storage.exists(oldPath.c_str())) return true;
  if (Storage.exists(newPath.c_str())) {
    LOG_ERR("FileBrowser", "Rename state target already exists: %s", newPath.c_str());
    return false;
  }
  moved = Storage.rename(oldPath.c_str(), newPath.c_str());
  if (!moved) LOG_ERR("FileBrowser", "Failed to move rename state: %s -> %s", oldPath.c_str(), newPath.c_str());
  return moved;
}

void rollBackStatePath(const std::string& oldPath, const std::string& newPath, const bool moved) {
  if (moved && !Storage.rename(newPath.c_str(), oldPath.c_str())) {
    LOG_ERR("FileBrowser", "Failed to roll back rename state: %s -> %s", newPath.c_str(), oldPath.c_str());
  }
}
}  // namespace

std::string getFileExtension(const std::string& filename);

void formatFileName(const std::string& filename, char* buffer, const size_t bufferSize) {
  if (filename.empty()) {
    buffer[0] = '\0';
    return;
  }
  const bool isDirectory = filename.back() == '/';
  const size_t dot = isDirectory ? filename.size() - 1 : filename.rfind('.');
  const int length = static_cast<int>(dot == std::string::npos ? filename.size() : dot);
  const char* format = isDirectory && !UITheme::getInstance().getTheme().showsFileIcons() ? "[%.*s]" : "%.*s";
  snprintf(buffer, bufferSize, format, length, filename.c_str());
  // Compose only the display copy; filesystem lookup needs the raw entry bytes.
  utf8ComposeNfcInPlace(buffer);
}

void formatFileExtension(const std::string& filename, char* buffer, const size_t bufferSize) {
  buffer[0] = '\0';
  if (filename.empty() || filename.back() == '/') return;
  if (const char* extension = strrchr(filename.c_str(), '.')) snprintf(buffer, bufferSize, "%s", extension);
}

FileBrowserActivity::FileBrowserActivity(GfxRenderer& renderer, MappedInputManager& mappedInput,
                                         std::string initialPath, const Mode mode)
    : UiListActivity("FileBrowser", renderer, mappedInput, /*wantsTouchLongPress=*/true),
      mode(mode),
      basepath(initialPath.empty() ? "/" : std::move(initialPath)) {}

void FileBrowserActivity::loadFiles() {
  files.clear();
  prewarmedStart = -1;  // new folder contents: re-prewarm the visible window
  for (auto& entry : metaCache) entry.index = -1;

  auto root = Storage.open(basepath.c_str());
  if (!root || !root.isDirectory()) {
    return;
  }

  root.rewindDirectory();

  if (!fileNameBuffer) {
    LOG_ERR("FileBrowser", "fileNameBuffer not allocated");
    root.close();
    return;
  }

  // Size `files` once before the fill loop: doubling growth on a large folder
  // holds the old and new string blocks live across the final realloc. The
  // count-only pass reads no names, so filtered-out entries just over-reserve
  // by a few slots.
  size_t entryCount = 0;
  for (auto file = root.openNextFile(); file; file = root.openNextFile()) ++entryCount;
  root.rewindDirectory();
  files.reserve(entryCount);

  for (auto file = root.openNextFile(); file; file = root.openNextFile()) {
    file.getName(fileNameBuffer.get(), NAME_BUFFER_SIZE);
    const bool isDirectory = file.isDirectory();
    if ((!SETTINGS.showHiddenFiles && fileNameBuffer[0] == '.') ||
        strcmp(fileNameBuffer.get(), "System Volume Information") == 0) {
      continue;
    }

    if (isDirectory) {
      files.emplace_back(std::string(fileNameBuffer.get()) + "/");
    } else {
      std::string_view filename{fileNameBuffer.get()};
      if (mode == Mode::PickFirmware) {
        // Firmware picker: only show .bin files.
        if (FsHelpers::checkFileExtension(filename, ".bin")) {
          files.emplace_back(filename);
        }
      } else if (FsHelpers::hasReflowableBookExtension(filename) || FsHelpers::hasXtcExtension(filename) ||
                 FsHelpers::hasImageExtension(filename)) {
        files.emplace_back(filename);
      }
    }
  }
  root.close();
  FsHelpers::sortFileList(files);
}

// fui::ListProps::rowProvider — formats row `index` from files[index] into the
// activity's scratch buffers on demand. Runs on the render task only for the
// rows the list actually lays out, so nothing per-file is materialized beyond
// `files` itself. The label/value pointers stay valid until the next call,
// which is all the provider contract requires. The "[folder]" format is
// theme-dependent, but it's re-derived here on every
// repaint, so a theme change picked up while this activity was paused
// underneath another screen needs no cache invalidation.
void FileBrowserActivity::provideRow(void* ctx, const uint16_t index, fui::ListItem& item) {
  auto* self = static_cast<FileBrowserActivity*>(ctx);
  if (index >= self->files.size()) return;
  const std::string& entry = self->files[index];
  formatFileName(entry, self->rowNameBuf, sizeof(self->rowNameBuf));
  item.label = self->rowNameBuf;
  formatFileExtension(entry, self->rowExtBuf, sizeof(self->rowExtBuf));
  if (self->rowExtBuf[0] != '\0') {
    item.value = self->rowExtBuf;
  }
  item.icon = listIconFor(UITheme::getFileIcon(entry));
  item.actionValue = static_cast<int16_t>(index);
  if (self->catPose()) {
    // Badge / folder icon are painted by drawCatPoseRowExtras into the slot this blank reserves.
    item.icon = fui::bitmapFromIcon(icon_cp_blank_24);
    item.bold = entry.back() == '/';
    self->formatMeta(index);
    item.value = self->rowMetaBuf[0] ? self->rowMetaBuf : nullptr;
  }
}

bool FileBrowserActivity::catPose() const {
  return UITheme::getInstance().getMetrics().catPoseLayouts && mode == Mode::Books;
}

// Folder: entry count. File: size in bytes. Cached per row index for the current folder.
uint32_t FileBrowserActivity::cachedMeta(const int index) {
  for (const auto& entry : metaCache) {
    if (entry.index == index) return entry.value;
  }
  const std::string& name = files[static_cast<size_t>(index)];
  std::string path = basepath;
  if (path.back() != '/') path += '/';
  path += name;
  uint32_t value = 0;
  if (name.back() == '/') {
    path.pop_back();
    auto dir = Storage.open(path.c_str());
    if (dir && dir.isDirectory()) {
      for (auto file = dir.openNextFile(); file; file = dir.openNextFile()) ++value;
      dir.close();
    }
  } else {
    auto file = Storage.open(path.c_str());
    if (file) {
      value = static_cast<uint32_t>(file.size());
      file.close();
    }
  }
  metaCache[metaCacheNext] = MetaCacheEntry{static_cast<int16_t>(index), value};
  metaCacheNext = (metaCacheNext + 1) % META_CACHE_SIZE;
  return value;
}

// Meta text for row `index` into rowMetaBuf: "Reading 12%" / "46%" / "Finished" for recent books, else the file
// size or the folder's item count.
void FileBrowserActivity::formatMeta(const int index) {
  rowMetaBuf[0] = '\0';
  if (index < 0 || index >= static_cast<int>(files.size())) return;
  const std::string& name = files[static_cast<size_t>(index)];
  if (name.back() == '/') {
    snprintf(rowMetaBuf, sizeof(rowMetaBuf), tr(STR_FILE_ITEMS), static_cast<int>(cachedMeta(index)));
    return;
  }
  const auto& books = RECENT_BOOKS.getBooks();
  const size_t baseLen = basepath.size() == 1 ? 0 : basepath.size();
  for (size_t b = 0; b < books.size(); ++b) {
    const std::string& p = books[b].path;
    if (books[b].bookPercent < 0 || p.size() != baseLen + 1 + name.size()) continue;
    if (p.compare(0, baseLen, basepath, 0, baseLen) != 0 || p.compare(baseLen + 1, std::string::npos, name) != 0) continue;
    const int pct = books[b].bookPercent;
    if (pct >= 100) {
      snprintf(rowMetaBuf, sizeof(rowMetaBuf), "%s", tr(STR_FILE_DONE));
    } else if (b == 0) {
      snprintf(rowMetaBuf, sizeof(rowMetaBuf), tr(STR_FILE_READING), pct);
    } else {
      snprintf(rowMetaBuf, sizeof(rowMetaBuf), "%d%%", pct);
    }
    return;
  }
  const uint32_t bytes = cachedMeta(index);
  if (bytes >= 1024u * 1024u) {
    snprintf(rowMetaBuf, sizeof(rowMetaBuf), "%u.%u MB", static_cast<unsigned>(bytes / (1024u * 1024u)),
             static_cast<unsigned>((bytes % (1024u * 1024u)) * 10u / (1024u * 1024u)));
  } else {
    snprintf(rowMetaBuf, sizeof(rowMetaBuf), "%u KB", static_cast<unsigned>((bytes + 1023u) / 1024u));
  }
}

int FileBrowserActivity::breadcrumbHeight() const {
  return catPose() ? renderer.getLineHeight(SMALL_FONT_ID) + 4 + 14 : 0;  // chips + gap + 2px rule
}

// "SD > Books > Novels" chips under the title, the current folder filled black; leading folders give way to
// "..." when the path is wider than the screen. A 2px rule closes the band.
void FileBrowserActivity::drawBreadcrumb(const int y) const {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int left = metrics.contentSidePadding + 4;
  const int maxRight = renderer.getScreenWidth() - metrics.contentSidePadding;
  const int lineH = renderer.getLineHeight(SMALL_FONT_ID);
  const int chipH = lineH + 4;
  constexpr int kPad = 8;
  constexpr int kSep = 18;  // chevron between chips
  crumbCount_ = 0;

  // Segments: the card, then each folder of basepath.
  const char* segments[16];
  std::string names[16];
  int count = 0;
  names[count] = tr(STR_SD_CARD);
  segments[count] = names[count].c_str();
  ++count;
  size_t start = 1;
  while (start < basepath.size() && count < 16) {
    size_t slash = basepath.find('/', start);
    if (slash == std::string::npos) slash = basepath.size();
    if (slash > start) {
      names[count] = basepath.substr(start, slash - start);
      segments[count] = names[count].c_str();
      ++count;
    }
    start = slash + 1;
  }
  // Drop leading segments (after the card) until the chips fit.
  auto chipW = [&](const char* text) { return renderer.getTextWidth(SMALL_FONT_ID, text) + 2 * kPad; };
  int first = 1;
  auto totalW = [&]() {
    int w = chipW(segments[0]) + (first > 1 ? kSep + renderer.getTextWidth(SMALL_FONT_ID, "...") : 0);
    for (int i = first; i < count; ++i) w += kSep + chipW(segments[i]);
    return w;
  };
  while (first < count - 1 && left + totalW() > maxRight) ++first;

  int x = left;
  auto chevron = [&](const int at) {
    const int cy = y + chipH / 2;
    renderer.drawLine(at + 6, cy - 4, at + 10, cy, 2, true);
    renderer.drawLine(at + 10, cy, at + 6, cy + 4, 2, true);
  };
  for (int i = 0; i < count; ++i) {
    if (i > 0 && i < first) continue;
    if (i == first && first > 1) {
      chevron(x);
      x += kSep;
      renderer.drawText(SMALL_FONT_ID, x, y + 2, "...", true);
      x += renderer.getTextWidth(SMALL_FONT_ID, "...");
    }
    if (i > 0) {
      chevron(x);
      x += kSep;
    }
    const bool last = i == count - 1;
    const int w = std::min(chipW(segments[i]), maxRight - x);
    if (w <= 2 * kPad) break;
    if (last) {
      renderer.fillRoundedRect(x, y, w, chipH, 6, Color::Black);
    } else {
      renderer.drawRoundedRect(x, y, w, chipH, 2, 6, true);
      if (crumbCount_ < kMaxCrumbs) {
        // Finger-sized target: the chip plus the band around it.
        crumbRects_[crumbCount_] = fui::Rect{static_cast<int16_t>(x - kSep / 2), static_cast<int16_t>(y - 6),
                                             static_cast<int16_t>(w + kSep), static_cast<int16_t>(chipH + 12)};
        crumbDepth_[crumbCount_] = static_cast<int16_t>(i);
        ++crumbCount_;
      }
    }
    const auto text = renderer.truncatedText(SMALL_FONT_ID, segments[i], w - 2 * kPad,
                                             last ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR);
    renderer.drawText(SMALL_FONT_ID, x + kPad, y + 2, text.c_str(), !last,
                      last ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR);
    x += w;
  }
  catpose::drawRule(renderer, 0, y + chipH + 10, renderer.getScreenWidth(), 2);
}

// Icon slot: a folder outline, or the file type ("EPUB", "TXT", "XTC") in a small frame.
void FileBrowserActivity::drawCatPoseRowExtras(UiScreen& screen, const fui::ListProps& props, const fui::Rect& rect) {
  catpose::forEachDrawnRow(screen.target(), props, rect,
                           [&](const int index, const fui::ListItem&, const fui::Rect& row, const fui::ListRowLayout&) {
    if (index < 0 || index >= static_cast<int>(files.size())) return;
    const std::string& name = files[static_cast<size_t>(index)];
    const bool selected = props.selectedIndex == index;
    const int sidePad = props.sidePadding < 0 ? 8 : props.sidePadding;
    const int slotX = row.x + sidePad;
    const int slotW = props.iconSize > 0 ? props.iconSize : 24;
    const int midY = row.y + row.height / 2;
    if (name.back() == '/') {
      screen.target().bitmap(fui::Rect{static_cast<int16_t>(slotX + (slotW - 24) / 2), static_cast<int16_t>(midY - 12),
                                       24, 24},
                             fui::bitmapFromIcon(icon_folder_24), fui::BitmapMode::Center,
                             fui::Paint::solid(selected ? fui::Color::White : fui::Color::Black));
      return;
    }
    char badge[8] = {};
    const size_t dot = name.rfind('.');
    if (dot != std::string::npos) {
      size_t n = 0;
      for (size_t i = dot + 1; i < name.size() && n < sizeof(badge) - 1; ++i) {
        const char c = name[i];
        badge[n++] = (c >= 'a' && c <= 'z') ? static_cast<char>(c - 'a' + 'A') : c;
      }
    }
    if (!badge[0]) return;
    const int textW = renderer.getTextWidth(SMALL_FONT_ID, badge, EpdFontFamily::BOLD);
    const int lineH = renderer.getLineHeight(SMALL_FONT_ID);
    const int boxH = lineH;
    renderer.drawRoundedRect(slotX, midY - boxH / 2, slotW, boxH, 2, 4, !selected);
    renderer.drawText(SMALL_FONT_ID, slotX + std::max(2, (slotW - textW) / 2), midY - lineH / 2, badge, !selected,
                      EpdFontFamily::BOLD);
  });
}

// Batch-prewarm the CJK fallback glyphs for a bounded window of display names
// starting at the viewport top — one SD pass per list page (the reader TOC's
// refreshTocWindow pattern) instead of one unbounded pass over the whole
// folder. Getter form: no concatenated copy (a bare-new string append aborts
// under heap pressure). The last index covers the bottom path band: basepath
// (possibly a CJK folder name) draws in the same small font, so it must live
// in the same batch or it would evict the rows' glyphs when the heap gate
// disables union merging. (prewarmFallbackText appends the truncation
// ellipsis.)
void FileBrowserActivity::prewarmRowGlyphs(const int start) {
  const int total = static_cast<int>(files.size());
  int clamped = start;
  if (clamped > total - PREWARM_WINDOW) clamped = total - PREWARM_WINDOW;
  if (clamped < 0) clamped = 0;
  if (clamped == prewarmedStart) return;
  prewarmedStart = clamped;
  const int count = total - clamped < PREWARM_WINDOW ? total - clamped : PREWARM_WINDOW;

  struct PrewarmCtx {
    FileBrowserActivity* self;
    int first;
    int count;
  } prewarmCtx{this, clamped, count};
  renderer.prewarmFallbackText(
      uiScaleSpec().smallFontId,
      [](const void* ctx, uint32_t i) -> const char* {
        auto* c = const_cast<PrewarmCtx*>(static_cast<const PrewarmCtx*>(ctx));
        if (i < static_cast<uint32_t>(c->count)) {
          formatFileName(c->self->files[c->first + i], c->self->rowNameBuf, sizeof(c->self->rowNameBuf));
          return c->self->rowNameBuf;
        }
        return c->self->basepath.c_str();
      },
      &prewarmCtx, static_cast<uint32_t>(count) + 1);
}

void FileBrowserActivity::crumbActionTrampoline(const fui::ActionEvent& event, void* user) {
  auto* self = static_cast<FileBrowserActivity*>(user);
  self->app.clearTapFlash();
  self->goToFolderDepth(event.value);
}

// Jump up to the folder `depth` levels below the card root (0 = root), selecting the folder we came out of.
void FileBrowserActivity::goToFolderDepth(const int depth) {
  if (depth < 0) return;
  {
    // buildScreen() runs on the render task and reads basepath plus `files`; mutate only under the render lock.
    RenderLock lock(*this);
    size_t end = 0;
    int level = 0;
    while (level < depth) {
      const size_t slash = basepath.find('/', end + 1);
      end = slash == std::string::npos ? basepath.size() : slash;
      if (end >= basepath.size()) break;
      ++level;
    }
    if (level < depth || end >= basepath.size()) return;  // already there or deeper than the path
    // Child we leave, so the list keeps it selected.
    const size_t childEnd = basepath.find('/', end + 1);
    const std::string child = basepath.substr(end + 1, (childEnd == std::string::npos ? basepath.size() : childEnd) -
                                                           end - 1) +
                              "/";
    basepath = end == 0 ? "/" : basepath.substr(0, end);
    loadFiles();
    nav.selected = static_cast<int>(findEntry(child));
    nav.top = 0;
    nav.follow(listCount());
  }
  requestUpdate();
}

void FileBrowserActivity::onEnter() {
  UiListActivity::onEnter();
  app.on(ACTION_CRUMB, &FileBrowserActivity::crumbActionTrampoline, this);

  fileNameBuffer = makeUniqueNoThrow<char[]>(NAME_BUFFER_SIZE);
  if (!fileNameBuffer) {
    LOG_ERR("FileBrowser", "malloc failed for name buffer");
    return;
  }

  auto root = Storage.open(basepath.c_str());
  if (!root) {
    basepath = "/";
    loadFiles();
  } else if (!root.isDirectory()) {
    const std::string oldPath = basepath;
    basepath = FsHelpers::extractFolderPath(basepath);
    loadFiles();

    const auto pos = oldPath.find_last_of('/');
    const std::string fileName = oldPath.substr(pos + 1);
    // The first screen build pulls the viewport to it (ListNav follow-on-build).
    nav.selected = static_cast<int>(findEntry(fileName));
  } else {
    loadFiles();
  }
}

void FileBrowserActivity::onExit() {
  Activity::onExit();
  files.clear();
  fileNameBuffer.reset();
}

// To avoid traversing directories twice (once for cache clearing, once for deletion),
// we do both in one pass here, instead of using Storage.removeDir
bool FileBrowserActivity::removeDirFile(const std::string& fullPath) {
  auto file = Storage.open(fullPath.c_str());
  if (!file) {
    LOG_ERR("FileBrowser", "Failed to open for metadata clearing: %s", fullPath.c_str());
    return false;
  }

  if (!file.isDirectory()) {
    file.close();
    return removeBookFile(fullPath);
  }
  file.close();

  if (!fileNameBuffer) {
    LOG_ERR("FileBrowser", "fileNameBuffer not allocated");
    return false;
  }

  // Stack of (dirPath, postOrder): postOrder=true means rmdir this path after children are processed.
  std::vector<std::pair<std::string, bool>> stack;
  stack.reserve(16);
  stack.push_back({fullPath, false});

  while (!stack.empty()) {
    auto [currentPath, postOrder] = std::move(stack.back());
    stack.pop_back();

    if (postOrder) {
      if (!Storage.rmdir(currentPath.c_str())) {
        LOG_ERR("FileBrowser", "Failed to rmdir: %s", currentPath.c_str());
        return false;
      }
      continue;
    }

    auto dir = Storage.open(currentPath.c_str());
    if (!dir) {
      LOG_ERR("FileBrowser", "Failed to open dir: %s", currentPath.c_str());
      return false;
    }
    if (!dir.isDirectory()) {
      LOG_ERR("FileBrowser", "Not a directory: %s", currentPath.c_str());
      return false;
    }

    // Push this dir for post-order rmdir (after all children are processed).
    stack.push_back({currentPath, true});

    dir.rewindDirectory();
    for (auto entry = dir.openNextFile(); entry; entry = dir.openNextFile()) {
      entry.getName(fileNameBuffer.get(), NAME_BUFFER_SIZE);
      if (strcmp(fileNameBuffer.get(), ".") == 0 || strcmp(fileNameBuffer.get(), "..") == 0) {
        continue;
      }
      std::string entryPath = currentPath;
      if (entryPath.back() != '/') {
        entryPath += "/";
      }
      entryPath += fileNameBuffer.get();

      const bool isDir = entry.isDirectory();
      entry.close();

      if (isDir) {
        stack.push_back({std::move(entryPath), false});
      } else {
        if (!removeBookFile(entryPath)) {
          LOG_ERR("FileBrowser", "Failed to remove file: %s", entryPath.c_str());
          return false;
        }
      }
    }
  }

  return true;
}

void FileBrowserActivity::activateIndex(const int index) {
  (void)index;  // base already synced nav.selected to the tapped row
  // Activation navigates or opens; a lingering flash would gray an unrelated
  // row on the next list.
  app.clearTapFlash();
  activateSelected();
}

void FileBrowserActivity::onRowLongPress(const int index) {
  (void)index;  // base already synced nav.selected to the pressed row
  app.clearTapFlash();
  if (mode == Mode::Books) {
    showEntryActions();
  } else {
    activateSelected();
  }
}

#if FREEINK_CAP_TOUCH
void FileBrowserActivity::swipeDelete(const int index) {
  nav.selected = index;
  deleteSelected();
}
#endif

void FileBrowserActivity::activateSelected() {
  if (files.empty()) return;
  // A touch activation can carry a row index captured before a delete/reload
  // shrank the list; the next render re-registers the rows.
  if (nav.selected < 0 || nav.selected >= listCount()) return;

  const std::string& entry = files[nav.selected];
  bool isDirectory = (entry.back() == '/');

  // Firmware picker: select file -> return path; navigate into directories normally.
  if (mode == Mode::PickFirmware && !isDirectory) {
    std::string cleanBasePath = basepath;
    if (cleanBasePath.back() != '/') cleanBasePath += "/";
    ActivityResult res{FilePathResult{cleanBasePath + entry}};
    res.isCancelled = false;
    setResult(std::move(res));
    finish();
    return;
  }

  // buildScreen() runs on the render task and reads basepath plus `files`
  // through the row provider; mutate only under the render lock.
  RenderLock lock(*this);
  if (basepath.back() != '/') basepath += "/";

  if (isDirectory) {
    basepath += entry.substr(0, entry.length() - 1);
    loadFiles();
    nav.selected = 0;
    nav.top = 0;
    lock.unlock();
    requestUpdate();
  } else {
    const std::string fullPath = basepath + entry;
    lock.unlock();  // onSelectBook launches an activity; don't hold the lock across it
    onSelectBook(fullPath);
  }
}

void FileBrowserActivity::showEntryActions() {
  if (mode != Mode::Books || files.empty() || optionPopup.isActive() || nav.selected < 0 ||
      nav.selected >= listCount()) {
    return;
  }

  const bool isDirectory = files[nav.selected].back() == '/';
  static constexpr StrId FILE_OPTIONS[] = {StrId::STR_OPEN, StrId::STR_DELETE, StrId::STR_RENAME};
  static constexpr StrId DIRECTORY_OPTIONS[] = {StrId::STR_OPEN, StrId::STR_DELETE};
  optionPopup.show(StrId::STR_FILENAME, isDirectory ? DIRECTORY_OPTIONS : FILE_OPTIONS, isDirectory ? 2 : 3, 0,
                   [this](const int index) {
                     if (index == 0) {
                       activateSelected();
                     } else if (index == 1) {
                       deleteSelected();
                     } else if (index == 2) {
                       startRename();
                     }
                   });
  requestUpdate();
}

void FileBrowserActivity::deleteSelected() {
  if (files.empty() || nav.selected < 0 || nav.selected >= listCount()) return;

  std::string cleanBasePath = basepath;
  if (cleanBasePath.back() != '/') cleanBasePath += "/";
  const std::string entry = files[nav.selected];
  const std::string fullPath = cleanBasePath + entry;

  auto handler = [this, fullPath](const ActivityResult& res) {
    if (res.isCancelled) {
      LOG_DBG("FileBrowser", "Delete cancelled by user");
      return;
    }

    LOG_DBG("FileBrowser", "Attempting to delete: %s", fullPath.c_str());
    if (!removeDirFile(fullPath)) {
      LOG_ERR("FileBrowser", "Failed to delete: %s", fullPath.c_str());
      return;
    }

    LOG_DBG("FileBrowser", "Deleted successfully");
    {
      RenderLock lock(*this);
      loadFiles();
      if (files.empty()) {
        nav.selected = 0;
      } else if (nav.selected >= listCount()) {
        nav.selected = listCount() - 1;
      }
      nav.follow(listCount());
    }
    requestUpdate(true);
  };

  auto confirmation = makeUniqueNoThrow<ConfirmationActivity>(renderer, mappedInput, tr(STR_DELETE_ITEM_CONFIRM),
                                                              utf8ComposeNfc(entry));
  if (!confirmation) {
    LOG_ERR("FileBrowser", "OOM: delete confirmation");
    return;
  }
  startActivityForResult(std::move(confirmation), std::move(handler));
}

void FileBrowserActivity::startRename() {
  if (files.empty() || nav.selected < 0 || nav.selected >= listCount()) return;

  const std::string oldEntry = files[nav.selected];
  if (oldEntry.back() == '/') return;

  std::string cleanBasePath = basepath;
  if (cleanBasePath.back() != '/') cleanBasePath += "/";
  const std::string oldPath = cleanBasePath + oldEntry;
  const std::string extension = getFileExtension(oldEntry);
  const std::string initialStem = utf8ComposeNfc(oldEntry.substr(0, oldEntry.size() - extension.size()));
  const size_t maxStemLength = NAME_BUFFER_SIZE - extension.size() - 1;
  auto keyboard = makeUniqueNoThrow<KeyboardEntryActivity>(renderer, mappedInput, tr(STR_RENAME), initialStem,
                                                           maxStemLength, InputType::Text);
  if (!keyboard) {
    LOG_ERR("FileBrowser", "OOM: rename keyboard");
    return;
  }
  startActivityForResult(std::move(keyboard), [this, oldPath, oldEntry, extension](const ActivityResult& result) {
    if (result.isCancelled) return;
    renameSelectedFile(oldPath, oldEntry, std::get<KeyboardResult>(result.data).text, extension);
  });
}

void FileBrowserActivity::renameSelectedFile(const std::string& oldPath, const std::string& oldEntry,
                                             const std::string& newStem, const std::string& extension) {
  const std::string newEntry = newStem + extension;
  if (newStem.empty() || newEntry.size() >= NAME_BUFFER_SIZE || !FsHelpers::isSafePathComponent(newEntry)) {
    LOG_ERR("FileBrowser", "Invalid rename target: %s", newEntry.c_str());
    return;
  }
  if (newEntry == utf8ComposeNfc(oldEntry)) return;

  const std::string parentPath = FsHelpers::extractFolderPath(oldPath);
  const std::string newPath = (parentPath == "/" ? parentPath : parentPath + "/") + newEntry;
  if (Storage.exists(newPath.c_str())) {
    LOG_ERR("FileBrowser", "Rename target already exists: %s", newPath.c_str());
    return;
  }

  const std::string oldCachePath = getBookCachePath(oldPath);
  const std::string newCachePath = getBookCachePath(newPath);
  const bool hasBookmarks = FsHelpers::hasReflowableBookExtension(oldPath);
  const std::string oldBookmarkPath = hasBookmarks ? BookmarkUtil::getBookmarkPath(oldPath) : "";
  const std::string newBookmarkPath = hasBookmarks ? BookmarkUtil::getBookmarkPath(newPath) : "";
  bool cacheMoved = false;
  bool bookmarksMoved = false;
  if (!moveStatePath(oldCachePath, newCachePath, cacheMoved)) return;
  if (!moveStatePath(oldBookmarkPath, newBookmarkPath, bookmarksMoved)) {
    rollBackStatePath(oldCachePath, newCachePath, cacheMoved);
    return;
  }
  if (!ClippingStore::moveBook(oldPath, newPath)) {
    LOG_ERR("FileBrowser", "Failed to rename file: %s -> %s", oldPath.c_str(), newPath.c_str());
    rollBackStatePath(oldBookmarkPath, newBookmarkPath, bookmarksMoved);
    rollBackStatePath(oldCachePath, newCachePath, cacheMoved);
    return;
  }

  RECENT_BOOKS.updatePath(oldPath, newPath, oldCachePath, newCachePath);
  if (APP_STATE.openEpubPath == oldPath) {
    APP_STATE.openEpubPath = newPath;
    if (!APP_STATE.saveToFile()) LOG_ERR("FileBrowser", "Failed to save renamed open-book path");
  }

  {
    RenderLock lock(*this);
    loadFiles();
    nav.selected = static_cast<int>(findEntry(newEntry));
    nav.follow(listCount());
  }
  requestUpdate(true);
}

bool FileBrowserActivity::handleCustomInput() {
  if (optionPopup.handleInput(mappedInput, [this] { requestUpdate(); })) return true;

  // Long press BACK (1s+) goes to root folder (Books mode only).
  // In firmware-pick mode we keep navigation simple: short Back = up dir / cancel.
  if (mode == Mode::Books && mappedInput.wasReleased(MappedInputManager::Button::Back) &&
      mappedInput.getHeldTime() >= GO_HOME_MS && basepath != "/") {
    {
      // buildScreen() runs on the render task and reads basepath plus `files`
      // through the row provider; mutate only under the render lock.
      RenderLock lock(*this);
      basepath = "/";
      loadFiles();
      nav.selected = 0;
      nav.top = 0;
    }
    requestUpdate();
    return true;
  }

  return false;
}

bool FileBrowserActivity::handleButtons() {
  if (mode == Mode::Books && mappedInput.wasLongPressed(MappedInputManager::Button::Confirm, GO_HOME_MS)) {
    app.clearTapFlash();
    showEntryActions();
    return true;
  }

  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    activateSelected();
    return true;
  }

  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    // Short press: go up one directory, or go home if at root
    if (mappedInput.getHeldTime() < GO_HOME_MS) {
      if (basepath != "/") {
        const std::string oldPath = basepath;

        {
          // buildScreen() runs on the render task and reads basepath plus `files`
          // through the row provider; mutate only under the render lock.
          RenderLock lock(*this);
          basepath.replace(basepath.find_last_of('/'), std::string::npos, "");
          if (basepath.empty()) basepath = "/";
          loadFiles();

          const auto pos = oldPath.find_last_of('/');
          const std::string dirName = oldPath.substr(pos + 1) + "/";
          nav.selected = static_cast<int>(findEntry(dirName));
          nav.top = 0;
          nav.follow(listCount());
        }

        requestUpdate();
      } else if (mode == Mode::PickFirmware) {
        // Firmware picker at root: cancel back to caller instead of going home.
        ActivityResult res;
        res.isCancelled = true;
        setResult(std::move(res));
        finish();
      } else {
        onGoHome();
      }
    }
    return true;
  }

  return false;
}

void FileBrowserActivity::render(RenderLock&& lock) {
  if (optionPopup.processRender(renderer, mappedInput)) return;
  UiListActivity::render(std::move(lock));
}

std::string getFileExtension(const std::string& filename) {
  if (filename.back() == '/') {
    return "";
  }
  const auto pos = filename.rfind('.');
  return filename.substr(pos);
}

void FileBrowserActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  // Content below the GUI.drawHeader band, above the button hints.
  screen.setContentMarginFromScreen(fui::Insets{static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
                                                static_cast<int16_t>(metrics.buttonHintsHeight), 0});
  if (catPose()) {
    // Breadcrumb under the header, the hold hint + position line above the hints (drawFooter).
    screen.spacer(static_cast<int16_t>(breadcrumbHeight() + 4));
    screen.takeBottom(static_cast<int16_t>(renderer.getLineHeight(SMALL_FONT_ID) + 12));
    for (int k = 0; k < crumbCount_; ++k) {
      screen.frame().hit(crumbRects_[k], ACTION_CRUMB, crumbDepth_[k], fui::InputTouch);
    }
  } else {
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));
  }

  // Full path band at the bottom: separator on top, left-truncated so the
  // deepest directory stays visible.
  if (!catPose()) {
    const int pathLineHeight = renderer.getLineHeight(SMALL_FONT_ID);
    const fui::Rect band = screen.takeBottom(static_cast<int16_t>(pathLineHeight + metrics.verticalSpacing));
    screen.target().fill(fui::Rect{band.x, band.y, band.width, 3}, fui::Paint::solid(fui::Color::Black));
    const int pathY =
        band.y + metrics.verticalSpacing / 2 + (band.height - metrics.verticalSpacing / 2 - pathLineHeight) / 2;
    const int pathMaxWidth = band.width - metrics.contentSidePadding * 2;
    const char* pathStr = basepath.c_str();
    const char* pathDisplay = pathStr;
    char leftTruncBuf[256];
    if (renderer.getTextWidth(SMALL_FONT_ID, pathStr) > pathMaxWidth) {
      const char ellipsis[] = "\xe2\x80\xa6";  // UTF-8 ellipsis (…)
      const int ellipsisWidth = renderer.getTextWidth(SMALL_FONT_ID, ellipsis);
      const int available = pathMaxWidth - ellipsisWidth;
      // Walk forward from the start until the suffix fits, skipping UTF-8 continuation bytes
      const char* p = pathStr;
      while (*p) {
        if (renderer.getTextWidth(SMALL_FONT_ID, p) <= available) break;
        ++p;
        while (*p && (static_cast<unsigned char>(*p) & 0xC0) == 0x80) ++p;
      }
      snprintf(leftTruncBuf, sizeof(leftTruncBuf), "%s%s", ellipsis, p);
      pathDisplay = leftTruncBuf;
    }
    renderer.drawText(SMALL_FONT_ID, band.x + metrics.contentSidePadding, pathY, pathDisplay);
  }

  if (files.empty()) {
    screen.centeredText(mode == Mode::PickFirmware ? tr(STR_NO_BIN_FILES) : tr(STR_NO_FILES_FOUND),
                        screen.theme().bodyText);
    return;
  }

  fui::ListProps props;
  props.rowProvider = &FileBrowserActivity::provideRow;
  props.rowProviderCtx = this;
  props.count = static_cast<uint16_t>(files.size());
  props.action = ACTION_ROW;
  // Tap opens/navigates; long-press shows entry actions (physical buttons stay in loop()).
  props.inputMask = fui::InputTouch | fui::InputLongPress;
  props.valueInset = 8;  // air between the extension and the row edge
  // Names use up to two small-font lines; shared list layout sizes each row.
  fui::TextStyle label = screen.theme().smallText;
  label.maxLines = 2;
  props.labelText = label;

  // The trailing value here is just the short extension: skip the balanced
  // 60%-band wrap cap and let both name lines run the full width before it.
  props.balanceWrappedLabelWithValue = false;
  if (catPose()) {
    // Design: 16px names in 48px rows, a 44px badge slot, size/progress in the value slot.
    props.labelText = screen.theme().bodyText;
    props.labelText.maxLines = 1;
    props.iconSize = 44;
    props.textGap = 12;
  }
  syncListViewport(screen, props);
  // Prewarm the window at the final viewport (syncListViewport just applied
  // follow/clamping to nav.top) before the list resolves rows through the
  // provider.
  prewarmRowGlyphs(nav.top);
#if FREEINK_CAP_TOUCH
  if (mode == Mode::Books) configureSwipeDelete(screen, props);
#endif
  const fui::Rect listRect = screen.body();
  screen.list(props);
  if (catPose()) drawCatPoseRowExtras(screen, props, listRect);
}

void FileBrowserActivity::drawChrome() {
  const auto pageWidth = renderer.getScreenWidth();
  const auto& metrics = UITheme::getInstance().getMetrics();

  std::string folderName =
      (mode == Mode::PickFirmware)
          ? std::string(tr(STR_SELECT_FIRMWARE_FILE))
          : ((basepath == "/") ? std::string(tr(STR_SD_CARD)) : basepath.substr(basepath.rfind('/') + 1));
  // Header via GUI.drawHeader (already FreeInkUI-themed) for the battery
  // indicator; the rest of the screen renders through the app.
  if (catPose()) {
    // Design: a fixed title, the folder path as breadcrumb chips beneath it.
    GUI.drawHeader(renderer, Rect{0, metrics.topPadding, pageWidth, metrics.headerHeight}, tr(STR_BROWSE_FILES));
    drawBreadcrumb(metrics.topPadding + metrics.headerHeight + 2);
    return;
  }
  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, pageWidth, metrics.headerHeight}, folderName.c_str());
}

void FileBrowserActivity::drawFooter() {
  if (catPose()) {
    // Hold hint left, position right, a hairline over them.
    const auto& metrics = UITheme::getInstance().getMetrics();
    const int lineH = renderer.getLineHeight(SMALL_FONT_ID);
    const int top = renderer.getScreenHeight() - metrics.buttonHintsHeight - lineH - 12;
    const int x = metrics.contentSidePadding + 4;
    const int right = renderer.getScreenWidth() - metrics.contentSidePadding - 4;
    catpose::drawHairline(renderer, 0, top, renderer.getScreenWidth());
    if (!files.empty()) {
      renderer.drawText(SMALL_FONT_ID, x, top + 6, tr(STR_HOLD_OPEN_FOR_ACTIONS), true);
      char pos[24];
      snprintf(pos, sizeof(pos), "%d/%d", static_cast<int>(nav.selected) + 1, static_cast<int>(files.size()));
      renderer.drawText(SMALL_FONT_ID, right - renderer.getTextWidth(SMALL_FONT_ID, pos), top + 6, pos, true);
    }
    const char* backLabel = basepath == "/" ? tr(STR_HOME) : tr(STR_FOLDER_UP);
    const auto labels = mappedInput.mapLabels(backLabel, files.empty() ? "" : tr(STR_OPEN),
                                              files.empty() ? "" : tr(STR_DIR_UP), files.empty() ? "" : tr(STR_DIR_DOWN));
    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
    return;
  }
  const char* backLabel = (basepath == "/") ? (mode == Mode::PickFirmware ? tr(STR_BACK) : tr(STR_HOME)) : tr(STR_BACK);
  // In PickFirmware mode, Confirm on a .bin returns the path to the caller (not "open"); show
  // STR_SELECT instead. Directories in the same picker still descend, so keep STR_OPEN there.
  const bool selectingFirmwareFile = mode == Mode::PickFirmware && !files.empty() && nav.selected >= 0 &&
                                     nav.selected < listCount() && files[nav.selected].back() != '/';
  const char* confirmLabel = files.empty() ? "" : (selectingFirmwareFile ? tr(STR_SELECT) : tr(STR_OPEN));
  const auto labels = mappedInput.mapLabels(backLabel, confirmLabel, files.empty() ? "" : tr(STR_DIR_UP),
                                            files.empty() ? "" : tr(STR_DIR_DOWN));
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
}

size_t FileBrowserActivity::findEntry(const std::string& name) const {
  const auto entry = std::find(files.begin(), files.end(), name);
  return entry != files.end() ? static_cast<size_t>(entry - files.begin()) : 0;
}
