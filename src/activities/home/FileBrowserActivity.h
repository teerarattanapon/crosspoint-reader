#pragma once

#include <memory>
#include <string>
#include <vector>

#include "activities/UiListActivity.h"
#include "components/OptionPopup.h"

class FileBrowserActivity final : public UiListActivity {
 public:
  // Books = standard reader browser; PickFirmware = filter to .bin only and return path via ActivityResult.
  enum class Mode { Books, PickFirmware };

 private:
  // File actions
  bool removeDirFile(const std::string& fullPath);
  void showEntryActions();
  void startRename();
  void renameSelectedFile(const std::string& oldPath, const std::string& oldEntry, const std::string& newStem,
                          const std::string& extension);
  void deleteSelected();

  Mode mode = Mode::Books;

  // Files state
  std::string basepath = "/";
  std::vector<std::string> files;
  std::unique_ptr<char[]> fileNameBuffer;
  OptionPopup optionPopup;

  // Pull-based rows: the SDK list resolves each drawn row on demand through
  // provideRow() (fui::ListProps::rowProvider), so the only per-file
  // residency is `files` itself — no full-length rowNames/rowExtensions/
  // rowItems arrays (a 1000-file folder used to pin ~100KB of vectors plus a
  // heap copy of every display name, which aborted under -fno-exceptions
  // when the contiguous blocks no longer fit). The label/value strings for
  // the row being laid out live in these scratch buffers; the provider
  // contract only needs them valid until the next provideRow() call.
  static constexpr size_t ROW_NAME_BUF_SIZE = 512;  // NAME_BUFFER_SIZE + "[]" + terminator slack
  char rowNameBuf[ROW_NAME_BUF_SIZE]{};
  char rowExtBuf[16]{};
  // CatPose layout: type badge or folder icon in the icon slot, a meta value per row (reading progress for
  // recent books, file size, folder item count) and a breadcrumb instead of the bottom path band. Sizes and
  // counts cost an SD open, so the visible rows' values are cached until the folder reloads.
  struct MetaCacheEntry {
    int16_t index = -1;
    uint32_t value = 0;
  };
  static constexpr int META_CACHE_SIZE = 32;
  MetaCacheEntry metaCache[META_CACHE_SIZE]{};
  int metaCacheNext = 0;
  char rowMetaBuf[40]{};
  bool catPose() const;
  uint32_t cachedMeta(int index);
  void formatMeta(int index);
  int breadcrumbHeight() const;
  void drawBreadcrumb(int y) const;
  // Breadcrumb chips above the current folder, as drawn this frame (drawChrome runs before buildScreen on the render
  // task), so a tap on one jumps up to that folder. Depth = number of folders below the card root.
  static constexpr freeink::ui::ActionId ACTION_CRUMB = ACTION_USER;
  static constexpr int kMaxCrumbs = 16;
  mutable freeink::ui::Rect crumbRects_[kMaxCrumbs]{};
  mutable int16_t crumbDepth_[kMaxCrumbs]{};
  mutable int crumbCount_ = 0;
  void goToFolderDepth(int depth);
  static void crumbActionTrampoline(const freeink::ui::ActionEvent& event, void* user);
  void drawCatPoseRowExtras(UiScreen& screen, const freeink::ui::ListProps& props, const freeink::ui::Rect& rect);
  static void provideRow(void* ctx, uint16_t index, freeink::ui::ListItem& item);

  // CJK fallback glyphs are prewarmed for a bounded window of rows around the
  // viewport (one SD pass per list page, like the reader TOC) instead of the
  // whole folder. -1 = nothing prewarmed; reset by loadFiles().
  static constexpr int PREWARM_WINDOW = 24;
  int prewarmedStart = -1;
  void prewarmRowGlyphs(int start);

  int listCount() const override { return static_cast<int>(files.size()); }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  void onRowLongPress(int index) override;
#if FREEINK_CAP_TOUCH
  bool canSwipeDelete(int index) const override { return mode == Mode::Books && index >= 0 && index < listCount(); }
  void swipeDelete(int index) override;
#endif
  // Long-press BACK goes to root; short Back goes up a directory (home/cancel at
  // root), and Confirm activates on release while a hold opens file actions.
  bool handleCustomInput() override;
  bool handleButtons() override;
  // Header shows the current folder name (battery indicator via GUI.drawHeader);
  // footer labels depend on path depth and picker mode.
  void drawChrome() override;
  void drawFooter() override;
  void activateSelected();

  // Data loading
  void loadFiles();
  size_t findEntry(const std::string& name) const;

 public:
  explicit FileBrowserActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, std::string initialPath = "/",
                               Mode mode = Mode::Books);
  void onEnter() override;
  void onExit() override;
  void render(RenderLock&& lock) override;
};
