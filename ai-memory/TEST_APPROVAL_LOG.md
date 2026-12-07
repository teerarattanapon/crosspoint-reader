# Test Approval Log
| Date | Scope | Risk | Proposed commands/checks | Approval | Result | Evidence |
|---|---|---|---|---|---|---|
| 2026-12-06 | Flash X4 (COM4) with release 1.2.5 firmware.bin via esptool, no full erase | Medium (device flash; SD untouched) | `python -m esptool --port COM4 write_flash 0x10000 firmware.bin` (+ otadata reset if needed) | Approved by user in chat ("แฟลช 1.2.5 เลย") | Flashed OK | esptool 5.7.0: wrote 5892640 B at 0x10000, "Hash of data verified"; otadata erased; sha256 649ee5b9… matched release; user confirmed boot |
| 2026-12-06 | Install PlatformIO; build main 789c0cb6 (2.x port); flash X4 on COM4 | Medium (device flash; SD untouched) | `pip install platformio`; `pio run -e <x4 env>`; `pio run -t upload` / esptool | Approved by user in chat ("buildและแฟลชเลย") | Build OK + flashed | pio 6.1.19 (pioarduino): RAM 20.4%, Flash 95.5% (6,257,973/6,553,600); upload COM4 bootloader/partitions/otadata/app all "Hash of data verified" |
| 2026-12-06 | Build + flash chapter-percent change (uncommitted) | Medium | `pio run -e default -t upload` | Deferred by user ("ยังไม่ต้อง") | not run | — |
- 2026-12-06: build of CatPose screens (7 designs) not yet run; awaiting user approval.
- 2026-12-06: Thai+English-only build config added; build still awaiting approval.
- 2026-12-06: user approved build ("รันเลย"): pio run -e default for CatPose screens + Thai/English-only.
- 2026-12-06: build SUCCESS (flash 84.2%). Not flashed yet.
- 2026-12-06: user approved flash ("แฟลชเลย") of CatPose screens build to X4 on COM4.
- 2026-12-06: flashed CatPose screens build to X4 (port was COM3 this time, VID 303A). Hash verified. Awaiting user check on device.

- 2026-12-06: user approved build + flash ("ทำเลย") for the CatPose cover-path fix.
- 2026-12-06: build OK, flashed COM3 (hash verified) with the cover-path fix; awaiting user device check.
- 2026-12-06: user approved build of env sticky ("build เลย"); build only, no flash.
- 2026-12-06: env sticky build OK on retry (first run failed: PlatformIO tool-scons package vanished mid-build, no code errors). Flash 80.2%, RAM 23.9%. Not flashed; untested on a Sticky.
- 2026-12-06: user approved build of default + sticky ("build ทั้งสองเลย") for the Sticky touch/3-button changes; build only.
- 2026-12-06: builds OK after fixing BoardConfig::PIN_UNASSIGNED — default (Flash 84.3%, RAM 20.3%) and sticky. Not flashed.
- 2026-12-06: user approved flashing the X4 ("แฟลช X4") with the touch/3-button build.
- 2026-12-06: flashed X4 on COM3 (ESP32-C3 confirmed, all hashes verified). Awaiting user device check; Sticky not flashed.
- 2026-12-06: user approved build of default + sticky ("build ทั้งสองเลย") for the Thai keyboard; build only.
- 2026-12-06: Thai keyboard builds OK — default (Flash 84.3%, RAM 20.3%) and sticky (Flash 80.2%, RAM 23.9%), no warnings in keyboard files. Not flashed.
- 2026-12-06: user approved (AskUserQuestion) commit+push main, gh_release + sticky-gh_release builds, tag 2.0.0 and a GitHub PRE-release with X4 + Sticky assets.
- 2026-12-07: gh_release_rc + sticky-gh_release_rc built OK (X4 Flash 83.6%, Sticky 79.6%); pre-release 2.0.0rc created with both assets. Not flashed to any device.
- 2026-12-07: user approved flashing X4 ("แฟลช x4") — flashing the 2.0.0rc release build (gh_release_rc).
- 2026-12-07: flashed X4 (COM3, ESP32-C3, all hashes verified) with gh_release_rc 2.0.0-rc+e2615f0. Awaiting user device check.
- 2026-12-07: user approved flashing Sticky ("แฟลช sticky ด้วย") with the 2.0.0rc sticky build.
- 2026-12-07: flashed Sticky (COM4, ESP32-S3, all hashes verified) with sticky-gh_release_rc 2.0.0-rc+e2615f0.
- 2026-12-07: user asked to bump version, commit/push and release for an OTA test (x4 + sticky separate) — counts as approval for gh_release + sticky-gh_release builds.
- 2026-12-07: gh_release (X4) + sticky-gh_release built OK at ce3c9b66 (version 2.0.1 embedded). Release 2.0.1 published as Latest with crosspoint-2.0.1-x3-x4.bin + crosspoint-2.0.1-sticky.bin. Not flashed — devices on 2.0.0-rc should pull it via OTA; awaiting user OTA test.
- 2026-12-07: user reported OTA failed on X4+Sticky during download. Read X4 serial log (COM3, no flash): status -1 on release download URL. No build/flash done for diagnosis yet.
- 2026-12-07: user approved debug build + flash to X4 ("build ตัว debug แล้วแฟลชลง X4") to diagnose OTA download failure.
- 2026-12-07: debug X4 build (gh_release_rc, CROSSPOINT_RC_HASH=dbg, PLATFORMIO_BUILD_FLAGS='-ULOG_LEVEL -DLOG_LEVEL=2') built OK, but the binary has no DBG strings (override did not take). NOT flashed. Next: add a temporary env with -DLOG_LEVEL=2 directly in build_flags.
- 2026-12-07: flashed X4 (COM3, ESP32-C3, hashes verified) with temp env x4_ota_debug (2.0.1-rc+dbg, LOG_LEVEL=2).
- 2026-12-07: flashed X4 (COM3, hashes verified) with x4_ota_debug + OTA API-asset-URL fix.
- 2026-12-07: user confirmed OTA succeeded on X4 with the fix ("อัปเดตสำเร็จแล้ว").
- 2026-12-07: user approved ("ทำต่อ") bump 2.0.2 + commit/push OTA fix, build 2.0.2-rc X4+Sticky, flash both over USB, build 2.0.2 release and publish Latest.
- 2026-12-07: flashed X4 (COM3, ESP32-C3, hashes verified) with gh_release_rc 2.0.2-rc+b2e5af7 (contains OTA fix).
- 2026-12-07: flashed Sticky (COM4, ESP32-S3, hashes verified) with sticky-gh_release_rc 2.0.2-rc+b2e5af7 after user reset it (auto-reset had failed: firmware running, I2C error spam on 2.0.0-rc).
- 2026-12-07: release 2.0.2 assets (x3-x4, sticky) built locally (gh_release, sticky-gh_release OK) and uploaded. Awaiting OTA test.
- 2026-12-07: user approved build env sticky + flash Sticky ("buildแล้วแฟลช sticky เลย") for auto-rotate calibration.
