#pragma once

#include <Arduino.h>
#include <Imu.h>

// TODO: Move enums into new header and share with CrossPointSettings.h
namespace CrossPointOrientation {
enum Value : uint8_t { PORTRAIT = 0, LANDSCAPE_CW = 1, INVERTED = 2, LANDSCAPE_CCW = 3 };
}

namespace CrossPointTiltPageTurn {
enum Value : uint8_t { TILT_OFF = 0, TILT_NORMAL = 1, TILT_INVERTED = 2 };
}

class HalTiltSensor;
extern HalTiltSensor halTiltSensor;  // Singleton

class HalTiltSensor {
  bool _available = false;
  mutable Imu _sdkImu;

  // Tilt gesture state machine
  bool _tiltForwardEvent = false;  // Consumed by wasTiltedForward()
  bool _tiltBackEvent = false;     // Consumed by wasTiltedBack()
  bool _hadActivity = false;       // Non-consuming flag for sleep timer
  bool _inTilt = false;            // Currently tilted past threshold
  bool _isAwake = false;           // Tracks power state
  unsigned long _initMs = 0;       // Timestamp of sensor init
  unsigned long _lastTiltMs = 0;   // Debounce / cooldown
  unsigned long _wakeMs = 0;       // Timestamp of last wake() for stabilization

  // Tuning constants
  static constexpr float RATE_THRESHOLD_DPS = 270.0f;      // Deg/sec speed to trigger flick
  static constexpr float NEUTRAL_RATE_DPS = 50.0f;         // Must stop moving below this rate before next trigger
  static constexpr unsigned long COOLDOWN_MS = 600;        // Minimum ms between triggers
  static constexpr unsigned long POLL_INTERVAL_MS = 50;    // 20 Hz polling
  static constexpr unsigned long WAKE_STABILIZE_MS = 300;  // Ignore readings after wake

  mutable unsigned long _lastPollMs = 0;

  // Auto-rotate: gravity direction in the screen plane -> reader orientation.
  int8_t _gravityCandidate = -1;         // Orientation the device currently points at, -1 = none / flat
  unsigned long _gravitySinceMs = 0;     // When _gravityCandidate last changed
  int8_t _rotateEvent = -1;              // Consumed by takeAutoOrientation()
  int8_t _lastEmitted = -1;              // Last orientation reported, so a held pose fires once
  unsigned long _lastGravityPollMs = 0;
  static constexpr unsigned long GRAVITY_POLL_MS = 250;   // 4 Hz is plenty for a held book
  static constexpr unsigned long ROTATE_STABLE_MS = 1000; // Pose must hold this long before turning
  static constexpr float FLAT_LIMIT_G = 0.55f;            // In-plane gravity below this (~33 deg tilt) = lying flat
  static constexpr float AXIS_MARGIN_G = 0.25f;           // Dominant axis must lead by this (hysteresis near 45 deg)

  bool readSample(float& ax, float& ay, float& gx, float& gy, float& gz) const;
  void updateGravity(float ax, float ay, unsigned long now);

 public:
  // Call after BoardConfig has selected the active device.
  void begin();

  // Enables tilt polling state
  bool wake();

  // Puts tilt polling state to sleep
  bool deepSleep();

  // True if an IMU is present on this device
  bool isAvailable() const { return _available; }

  // Poll the accelerometer and update tilt gesture state.
  // autoRotate keeps the IMU awake and tracks gravity for takeAutoOrientation().
  void update(const uint8_t mode, const uint8_t orientation, const bool inReader, const bool autoRotate = false);

  // Returns the orientation (CrossPointOrientation) the device has been held
  // in for ROTATE_STABLE_MS, once per change; -1 when there is nothing new.
  int takeAutoOrientation();

  // Returns true once per tilt-forward gesture (next page direction).
  // Consumed on read — subsequent calls return false until next gesture.
  bool wasTiltedForward();

  // Returns true once per tilt-back gesture (previous page direction).
  // Consumed on read.
  bool wasTiltedBack();

  // Non-consuming: true if any tilt activity occurred since last call.
  // Used to reset the auto-sleep inactivity timer.
  bool hadActivity();

  // Discard any pending tilt events (call when leaving reader or disabling tilt).
  void clearPendingEvents();
};
