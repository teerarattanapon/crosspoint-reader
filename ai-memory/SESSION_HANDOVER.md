# Session Handover
Updated: 2026-12-06
Task ID: build + flash 2.x main to X4
Done:
- Local main = origin/main 789c0cb6 (upstream 2.x + port: Thai, lock screen, CatPose, fork OTA; games dropped). Old history on backup/main-1.2.5.
- Built env `default` and flashed X4 on COM4 with `pio run -e default -t upload` (bootloader, partitions, otadata, app; no full erase). RAM 20.4%, Flash 95.5% (6,257,973 / 6,553,600 B) — little headroom.
Windows build setup lessons (this PC):
- Use pioarduino PlatformIO Core 6.1.19 (`pip install https://github.com/pioarduino/platformio-core/archive/refs/tags/v6.1.19.zip`), as CI does. Core 6.2.0 fights the platform over tool-scons versions (ModuleNotFoundError SCons.Tool.FortranCommon).
- Run pio from PowerShell, not Git Bash (ESP-IDF idf_tools refuses MSys), with PYTHONIOENCODING=utf-8 and PYTHONUTF8=1 (console is cp874; Thai output crashes pio).
- Global core.autocrlf=true used to make scripts/*_patches/*.patch CRLF (git apply failed). Fixed by commit 2d636fbd: .gitattributes `*.patch text eol=lf` (pushed to origin/main).
- X4's USB port disappears when the device is asleep/off; wake it before flashing.
Verification: build + flash hash-verified. On-device behaviour not yet confirmed by the user.
Next exact step: user tests on X4 (boot, Thai EPUB, PIN lock, CatPose, OTA check); mark progress.json items verified accordingly.
- 2026-12-06: user forgot the lock PIN. On the SD card (F:) changed `/.crosspoint/settings.json` "lockEnabled":1 -> 0 (1 byte; JSON valid). Backup on the card: `/.crosspoint/settings.json.bak-20261206`. lockPin_obf is left as is (XOR with device key, not readable as text). The user should set a new PIN on the device if they want the lock back.
- 2026-12-06: at the user's request, set Windows system locale to en-US (Nls\Locale 0409) and enabled UTF-8 code pages (ACP/OEMCP/MACCP=65001). Takes effect after a reboot; after that the console is UTF-8 and pio should not need PYTHONUTF8 (keep setting it anyway to be safe). Revert: Region > Administrative > Change system locale > Thai, untick "Beta: Use Unicode UTF-8".
- 2026-12-06: chapter percent on status bar (uncommitted). New setting statusBarChapterProgressPercentage (default 1, key in settings.json, web toggle, row in Customise Status Bar). BaseTheme::drawStatusBar now shows "3/12  25%  เล่ม 1%" (book % labelled with STR_BOOK_SHORT only when chapter % is shown). Root cause of "0%": the text was book-wide progress, so long multi-chapter books stay ~0%. Not built yet. Edit note: working tree files are CRLF (autocrlf=true); scripted edits must handle \r\n.
- 2026-12-06: design for home cover flow (left/right flips covers of recent books) on a Claude design canvas: https://claude.ai/artifact/9hD2mgfZJExJ5pN6Cpahn6 (private). Not implemented. Note: RecentBook stores only path/title/author/cover, so showing chapter/book % on home needs each book's progress.bin read. Current CatPose home: carousel of 5 (kVisibleCovers 3), side buttons walk covers.
- 2026-12-06: cover-flow home implemented (uncommitted, NOT built). ThemeMetrics.homeCoverFlow (CatPose true, homeRecentBooksCount 10, menuRowHeight 56). CatPoseTheme: status line only header; flow = header "Recent books  i / n", focused 264x390 tile + neighbours vertically centred, meta (title, author, chapter bar + "ตอนนี้ X% / ทั้งเล่ม Y%"), dots; thumbs at 378 px. HomeActivity: front Left/Right flip books, Up/Down (side buttons) walk menu, swipe L/R, 3-column touch, hints Left/Right. RecentBook gained chapterPercent/bookPercent (recent.json keys chapterPct/bookPct), set by EpubReaderActivity::saveProgress, saved in reader destructor. Both this and the chapter-% status bar change are uncommitted; build needs approval.
- 2026-12-06: added 7 screen designs to the same canvas (row 2: Reading, ReaderMenu, Chapters, Settings, Library, Files; row 3: WebSettings). Design only, not implemented.
- 2026-12-06: user asked to implement the 7 designed screens. Survey: screens use FreeInkUI fui::List (ListItem has label/subtitle/value/icon/bold/toggle/sectionHeading). Reader menu already has a progress band + list (SELECT_CHAPTER first); chapter list = TOC window list; settings = sections; library has no covers in rows; file browser value = extension; web = src/network/html/SettingsPage.html. Flash 95.5% used (~290 KB free). Proposed: adapt within fui components (small flash) vs pixel-faithful custom drawing; awaiting user's choice.

## 2026-12-06 flash usage survey (ELF of the 15:34 2.x build)
Image 6,257,973 / 6,553,600 B. Biggest: NotoSans reader fonts ~983KB (4 sizes x 4 styles), Thai word DAWG 546KB,
i18n strings 468KB (all ~30 langs; Thai 29KB), hyphenation tries 351KB (de 206KB), Ubuntu UI font 335KB, web pages 104KB.
Savings ideas (not done, user not asked yet): Thai+English-only i18n (~400KB, needs gen_i18n option), drop unused
hyphenation langs, drop italic font styles. Analysis script: scratchpad mapsize.py (map grouping) + nm --size-sort.

## 2026-12-06 CatPose screens implemented (uncommitted, NOT built)
User chose "ตรงตามแบบทุกจุด". Gated by ThemeMetrics::catPoseLayouts (CatPose only); other themes unchanged.
- Theme: CatPose list metrics (48px rows, inset 10, pad 14, radius 10, invert-fill selection, listSeparator
  light-grey rules via new ThemeMetrics::listSeparator -> tokens.listSeparator), left titles, header underline 0.
- Defaults: statusBarProgressBar=CHAPTER_PROGRESS, thickness THIN (new installs only; saved settings keep theirs).
- Reader menu: bottom sheet over the page still in the frame buffer (UiListActivity::clearFrame hook), header with
  title + bar + "หน้า a/b · ตอนนี้ x% · ทั้งเล่ม y%", row icons (new src/components/icons/catposeIcons.h, Pillow-
  rasterised Lucide since rsvg-convert is missing), hints ปิดเมนู/เลือก. Backdrop dropped after popup/rotation.
- Chapter list: ✓/▶/blank icons, current row bold + "หน้า a/b" + bar "กำลังอ่าน x%" + 3px frame, sub-header
  (book title, อ่านไปแล้ว x% ของเล่ม), foot line (legend, บทที่ n จาก m · หน้า p/q). Reader passes position.
- Row extras are placed by catpose::forEachDrawnRow (src/components/themes/catpose/CatPoseListRows.h), which replays
  fui::list layout with the themed props. If extras land misaligned on device, check that helper first.
- Settings: SettingsListActivity jumps straight into SettingsActivity (General); front Left/Right switch section in
  place (segmented 4-cell control), values as text (เปิด/ปิด), Reader section has dashed preview box; Back -> home.
- Library: 96px rows, 48x72 cover (Home thumb of recent books, grey tile otherwise), bar + status for recent books.
  Header count / search pill not moved (existing tabs + bottom readout kept).
- File browser: title เรียกดูไฟล์ + breadcrumb chips, type badge/folder icon slot, meta (progress/size/item count,
  cached per row), hold hint + position line, Back label ขึ้นไป.
- Web SettingsPage.html: black header (page-scoped), sticky category sidebar, outlined cards in 2-col grid, preview,
  Revert + Save to device. Static labels English like the other web pages.
- Not verified by any build yet. Watch: flash size, compile errors, alignment of drawn extras.

## 2026-12-06 Thai + English only (user request "ทำให้เหลือแค่ Thai and English ตัดคำและแปล")
- platformio.ini [base]: custom_i18n_builtin_langs = en,th (existing gen_i18n option; enum values stay stable,
  settings store the language code, a non-built-in saved language falls back to English).
- [base] build_flags: -DHYPHENATION_ENGLISH_ONLY=1 gates LanguageRegistry.cpp to the English trie only.
  Thai breaking (ThaiWordBreaker/DAWG) untouched. Expected saving ~325 KB (tries) + ~400 KB (strings). Not built yet.
- Upstream note: these are fork-only choices; keep them out of PRs to upstream.

## 2026-12-06 build OK
pio run -e default SUCCESS (2nd try; 1st failed on tr(ternary) in SettingsActivity — tr() is a macro taking the id).
Flash 5,520,705 / 6,553,600 B (84.2%, was 95.5%: -737 KB with en,th + English-only hyphenation). RAM 20.3%.
No warnings from edited files. Not flashed; not verified on device.
- 2026-12-06: flashed to X4 via COM3 (port number changes: check GetPortNames / VID_303A). Hash verified; device
  test by user pending. Do not mark verified until the user confirms on the X4.

## 2026-12-06 — CatPose home: cover image sometimes missing (fix, not built yet)
- Cause found in `HomeActivity::loadRecentCovers` (non-grid path): one failed thumb generation (`epub.load` result ignored, metadata cache not loaded, or a transient OOM on the 378px thumb) called `RECENT_BOOKS.updateBook(...,"")`, wiping the cover path for good; the book then showed the placeholder until reopened.
- Fix: cover flow (`metrics.homeCoverFlow`) now uses `loadGridCover` like the cover grid (parser on heap, generates from the EPUB source, never persists a cleared path); a recovered path is written back to RECENT_BOOKS; redraw requested after loading. Books already wiped recover on the next Home visit.
- Built and flashed 2026-12-06 (COM3, hash verified); waiting for the user to confirm covers on the X4.

## 2026-12-06 — CatPose on reTerminal Sticky (touch + Up/Down/OK), builds OK (default + sticky), not flashed
User flashed the `sticky` build and reported: tapping Settings on Home opened Library; Settings tabs not tappable; entering Settings flashed the old section list before CatPose. Sticky inputs (SDK profile): Up GPIO5, Down GPIO6, OK = power GPIO4 (click confirm, hold sleep); no Back/Left/Right (Back = left-edge swipe).
- Home: CatPose menu is a 2-col grid but touch used 1-col `rowTouch`. New theme API `hasMenuHitTest()/menuIndexAt()` (BaseTheme) — CatPose shares `menuGrid()` geometry between draw and hit-test; `HomeActivity::menuRect()` shared by draw + touch. New `gpio.hasOnlyUpDownConfirm()` (HalGPIO: touch + no left/right/back/ladder): Up/Down walk flow → menu tiles flat.
- Settings: `SettingsListActivity::forwardOnly` skips painting when it only forwards to a section (CatPose) → no flash. `SettingsActivity` tab cells are FUI hit targets (`ACTION_TAB`), `tabCellRect/firstShownTab`; Up/Down/OK boards: Up on first row focuses tab strip (outer ring), OK = next section, Down back to rows.
- Reader menu sheet: tap above the sheet closes (`ACTION_CLOSE`). File browser: breadcrumb chips tappable (`ACTION_CRUMB`, `goToFolderDepth`).
- Already fine, no change: button hints hidden on touch boards (BaseTheme), touch boards use SDK touch row heights.

## 2026-12-06 — Thai on-screen keyboard (Kedmanee), builds OK (default + sticky), not flashed
- Fork-local, SDK untouched: `keyboard_layouts::THAI_LAYOUT` = KeyboardLayoutId 0xF0 (past every SDK id; never passed to SDK). Appended `{THAI_LAYOUT, Language::TH}` to `KeyboardLayoutSet.h` ALL (bit 10, saved masks keep meaning). TH UI language → starts on Thai.
- Tables `TH_LAYOUT` / `TH_SHIFT_LAYOUT` in `KeyboardEntryActivity.cpp` (4 Kedmanee rows 12/12/11/12 incl. Shift+Del on row 4, bottom ?123/Lang/Space/OK; key ids = code points; marks labelled bare, UI fonts have U+0E01..0E5B but no U+25CC). Symbols layer borrows English. 51 keys < InteractionBuffer<56>.
- Cursor/wrap/tap-to-cursor/password-reveal use `clusterPrev/clusterNext` (Thai letter + combining marks as one unit); backspace still per code point. Cursor-char buffer 8 → 16 bytes, truncation on code point boundary.

## 2026-12-07 — Pre-release V2.0.0rc published
- Commit e2615f06 (all CatPose/Sticky/Thai keyboard/Thai+English work) pushed to origin/main. ai-memory/ and progress.json stay untracked.
- GitHub pre-release `2.0.0rc` (tag created on GitHub at e2615f06; the LOCAL tag 2.0.0rc is upstream's 91ed3ef8 — do not push local tags, fetch of origin tags may report a clobber). Assets: crosspoint-2.0.0rc-x3-x4.bin (gh_release_rc), crosspoint-2.0.0rc-sticky.bin (sticky-gh_release_rc), version 2.0.0-rc+e2615f0. https://github.com/teerarattanapon/crosspoint-reader/releases/tag/2.0.0rc
- release.yml CI (run 47676774928) builds 8 boards and re-uploads with --clobber only if all 8 succeed.
- Release workflow rule: pre-release tag must be `<version>rc`; final must equal platformio.ini version. For the real release make a NEW non-pre release (do not promote the rc: an rc build sees an equal-version rc as newer → endless update offer) and attach `firmware.bin` too so 1.2.5 X4 devices can OTA (1.2.5 looks for firmware.bin; partitions unchanged). Upstream already owns tags 2.0.0 / 2.1.0rc locally — consider a fork version bump.

## OTA test release 2.0.1 (2026-12-07)
- platformio.ini version 2.0.1, commit ce3c9b66 pushed to origin/main.
- GitHub release `2.0.1` (Latest, tag created on GitHub at ce3c9b66; local tag not created) with `crosspoint-2.0.1-x3-x4.bin` and `crosspoint-2.0.1-sticky.bin` (local copies in `.pio/release-2.0.1/`).
- CI release workflow will rebuild all 8 boards and clobber both assets (same commit).
- Both devices run 2.0.0-rc+e2615f0 → OTA should offer 2.0.1. 1.2.5 devices will fail with "No firmware.bin asset" (harmless).
- Next: user tests OTA on X4 and Sticky.
- OTA 2.0.0-rc → 2.0.1 FAILED on both devices: the update check finds 2.0.1, but the download fails. X4 serial: `[HTTP] wolfSSL request failed: status -1: https://github.com/.../releases/download/2.0.1/crosspoint-2.0.1-x3-x4.bin`, ~10 s after a TLS1.3 handshake ok; no SecureClient connect/DNS/handshake error printed for the 302 target (release-assets.githubusercontent.com, Location ~940 chars). The CI clobber had not happened yet. Root cause not yet known → needs a debug build (LOG_LEVEL=2, maybe FREEINK_WOLFSSL_DEBUG).
- ROOT CAUSE (debug log, 2026-12-07): github.com's 302 for /releases/download/... carries a 4203-char Content-Security-Policy header line; freeink SecureHttpClient::readLine has MAX_LINE 4096 → returns -1 before following the redirect. (Same SDK code is in upstream, so upstream OTA is likely affected too.)
- FIX (uncommitted): ReleaseJsonParser::setUseApiAssetUrl(true) captures the asset "url" (api.github.com/.../releases/assets/<id>) and OtaUpdater downloads it with `Accept: application/octet-stream` (302 straight to release-assets CDN, short headers). Temporary env `x4_ota_debug` in platformio.ini — remove before commit.
- Devices running the old firmware (2.0.0-rc, 2.0.1) cannot OTA at all; each needs one USB flash of the fixed build.
- VERIFIED on X4 by user (2026-12-07): with the fix, OTA 2.0.1-rc+dbg → release 2.0.1 succeeded (log: asset API URL → 2 hops → "Update completed"). X4 now runs the release 2.0.1 binary (WITHOUT the fix). Temp env removed; fix still uncommitted.
- Plan to finish: bump to 2.0.2, commit fix, USB-flash 2.0.2-rc builds (contain fix) to X4 + Sticky, publish release 2.0.2 → OTA test on both.
- 2.0.2 (2026-12-07): commit b2e5af7 (OTA fix + version) pushed. X4 + Sticky USB-flashed with 2.0.2-rc+b2e5af7. Release 2.0.2 Latest created; CI release workflow did NOT trigger this time (unknown why) → assets built locally and uploaded: crosspoint-2.0.2-x3-x4.bin, crosspoint-2.0.2-sticky.bin (copies in .pio/release-2.0.2/). Other 6 boards have no 2.0.2 asset. Awaiting user OTA test on both.
- Sticky note: 2.0.0-rc spammed I2C errors (i2cWriteReadNonStop ESP_ERR_INVALID_STATE) and USB auto-reset into bootloader failed until the user reset it. Check whether 2.0.2 still spams I2C errors.

## Auto-rotate on Sticky (2026-12-07, uncommitted, not built)
- User asked: reader should follow when the Sticky is physically rotated. Design approved ("ทำ").
- Setting `autoRotate` (STR_AUTO_ROTATE, Controls, hidden without IMU like tilt page turn).
- HalTiltSensor: wakes IMU when tilt OR autoRotate; updateGravity() at 4 Hz in reader: in-plane |g| < 0.55 = flat → no rotate; dominant axis must lead by 0.25 g; pose held 1 s → event once per change (manual orientation stays until device turned again). Drops gyro page-turn events on rotate.
- Axis→orientation table `kOrientationForUpAxis` in HalTiltSensor.cpp is a GUESS: calibrate with INF log "Auto-rotate pose: a=(ax, ay) -> n".
- EpubReaderActivity::loop takes the pose (not while a chapter builds) and calls applyOrientation(). XTC not supported (fixed images).
