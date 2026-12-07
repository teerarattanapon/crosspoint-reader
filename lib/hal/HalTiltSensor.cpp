#include "HalTiltSensor.h"

#include <Logging.h>

#include <cmath>

HalTiltSensor halTiltSensor;  // Singleton instance

namespace {
// Reader orientation for the in-plane axis that points up (reads +1 g).
// Index: 0 = +X, 1 = -X, 2 = +Y, 3 = -Y. Measured on a reTerminal Sticky
// (upright portrait reads a ~ (-0.9, 0.3); turned 90 deg clockwise, (-0.2, -0.8)).
// The two landscape entries were confirmed on the device: turning the Sticky
// clockwise from portrait needs LANDSCAPE_CCW.
constexpr int8_t kOrientationForUpAxis[4] = {
    CrossPointOrientation::INVERTED,
    CrossPointOrientation::PORTRAIT,
    CrossPointOrientation::LANDSCAPE_CW,
    CrossPointOrientation::LANDSCAPE_CCW,
};
}  // namespace

bool HalTiltSensor::readSample(float& ax, float& ay, float& gx, float& gy, float& gz) const {
  Imu::Sample sample;
  if (!_sdkImu.read(sample)) return false;
  ax = sample.ax;
  ay = sample.ay;
  gx = sample.gx;
  gy = sample.gy;
  gz = sample.gz;
  return true;
}

void HalTiltSensor::begin() {
  if (!_sdkImu.begin()) {
    LOG_ERR("GYR", "SDK IMU not found");
    return;
  }
  // begin() leaves the sensors sampling; stand them by until tilt page turn
  // actually wakes them, so a disabled IMU doesn't drain the battery.
  if (!_sdkImu.sleep()) {
    LOG_ERR("GYR", "IMU standby failed");
  }
  // Tilt detection reads the gyro; accelerometer-only parts (SC7A20H) can't drive it.
  _available = _sdkImu.hasGyroscope();
  if (!_available) {
    LOG_INF("GYR", "IMU has no gyroscope");
    return;
  }
  _initMs = millis();
  _lastPollMs = millis();
  LOG_INF("GYR", "SDK IMU initialized");
}

bool HalTiltSensor::wake() {
  if (!_available) {
    return false;
  }

  if (!_sdkImu.wake()) {
    LOG_ERR("GYR", "IMU wake failed");
    return false;
  }

  _lastPollMs = millis();
  _lastTiltMs = millis();
  _wakeMs = millis();
  _isAwake = true;
  return true;
}

bool HalTiltSensor::deepSleep() {
  if (!_available) {
    return false;
  }

  if (!_sdkImu.sleep()) {
    LOG_ERR("GYR", "IMU sleep failed");
    return false;
  }

  clearPendingEvents();
  _inTilt = false;
  _isAwake = false;
  return true;
}

void HalTiltSensor::updateGravity(const float ax, const float ay, const unsigned long now) {
  const float fx = fabsf(ax);
  const float fy = fabsf(ay);
  int8_t candidate = -1;  // flat (on a table, or reading lying down): never rotate
  if (sqrtf(ax * ax + ay * ay) >= FLAT_LIMIT_G) {
    if (fx > fy + AXIS_MARGIN_G) {
      candidate = kOrientationForUpAxis[ax > 0 ? 0 : 1];
    } else if (fy > fx + AXIS_MARGIN_G) {
      candidate = kOrientationForUpAxis[ay > 0 ? 2 : 3];
    } else {
      candidate = _gravityCandidate;  // near the 45 degree diagonal: keep the current pose
    }
  }

  if (candidate != _gravityCandidate) {
    _gravityCandidate = candidate;
    _gravitySinceMs = now;
    LOG_INF("GYR", "Auto-rotate pose: a=(%.2f, %.2f) -> %d", ax, ay, candidate);
    return;
  }

  if (candidate >= 0 && candidate != _lastEmitted && (now - _gravitySinceMs) >= ROTATE_STABLE_MS) {
    _rotateEvent = candidate;
    _lastEmitted = candidate;
    _hadActivity = true;
    // Turning the device can read as a flick on the gyro: drop page turns from it.
    _tiltForwardEvent = false;
    _tiltBackEvent = false;
    _lastTiltMs = now;
    LOG_INF("GYR", "Auto-rotate to %d", candidate);
  }
}

int HalTiltSensor::takeAutoOrientation() {
  const int val = _rotateEvent;
  _rotateEvent = -1;
  return val;
}

void HalTiltSensor::update(const uint8_t mode, const uint8_t orientation, const bool inReader,
                           const bool autoRotate) {
  if (!_available) {
    return;
  }

  const bool tiltOn = mode != CrossPointTiltPageTurn::TILT_OFF;
  const bool wanted = tiltOn || autoRotate;
  // State machine: wake up or sleep based on the enabled features
  if (wanted && !_isAwake) {
    _isAwake = wake();
    return;
  } else if (!wanted && _isAwake) {
    _isAwake = !deepSleep();
    return;
  }

  // If disabled, skip the rest of the polling logic and avoid unnecessary I2C traffic in non-reader activities
  if (!wanted || !inReader) {
    return;
  }

  const unsigned long now = millis();
  // Stabilization: discard readings during gyro startup transient
  if ((now - _wakeMs) < WAKE_STABILIZE_MS) {
    return;
  }

  const bool gyroDue = tiltOn && (now - _lastPollMs) >= POLL_INTERVAL_MS;
  const bool gravityDue = autoRotate && (now - _lastGravityPollMs) >= GRAVITY_POLL_MS;
  if (!gyroDue && !gravityDue) {
    return;
  }

  float ax, ay, gx, gy, gz;
  if (!readSample(ax, ay, gx, gy, gz)) {
    return;
  }

  if (gravityDue) {
    _lastGravityPollMs = now;
    updateGravity(ax, ay, now);
  }
  if (!gyroDue) {
    return;
  }
  _lastPollMs = now;

  // Map the gyro axis to left/right tilt based on reader orientation.
  // On the X3 PCB: X axis = left/right in portrait, Y axis = left/right in landscape.
  float tiltAxis;
  switch (orientation) {
    case CrossPointOrientation::PORTRAIT:
      tiltAxis = mode == CrossPointTiltPageTurn::TILT_INVERTED ? -gx : gx;
      break;
    case CrossPointOrientation::INVERTED:
      tiltAxis = mode == CrossPointTiltPageTurn::TILT_INVERTED ? gx : -gx;
      break;
    case CrossPointOrientation::LANDSCAPE_CW:
      tiltAxis = mode == CrossPointTiltPageTurn::TILT_INVERTED ? gy : -gy;
      break;
    case CrossPointOrientation::LANDSCAPE_CCW:
      tiltAxis = mode == CrossPointTiltPageTurn::TILT_INVERTED ? -gy : gy;
      break;
    default:
      tiltAxis = gx;
      break;
  }

  if (_inTilt) {
    // Wait for device to return to neutral before allowing next trigger
    if (fabsf(tiltAxis) < NEUTRAL_RATE_DPS) {
      _inTilt = false;
    }
  } else {
    // Check for new tilt gesture (with cooldown)
    if ((now - _lastTiltMs) >= COOLDOWN_MS) {
      if (tiltAxis > RATE_THRESHOLD_DPS) {
        _tiltForwardEvent = true;
        _hadActivity = true;
        _inTilt = true;
        _lastTiltMs = now;
        LOG_INF("GYR", "Forward Trigger=(%.1f) dps", tiltAxis);
      } else if (tiltAxis < -RATE_THRESHOLD_DPS) {
        _tiltBackEvent = true;
        _hadActivity = true;
        _inTilt = true;
        _lastTiltMs = now;
        LOG_INF("GYR", "Backward Trigger=(%.1f) dps", tiltAxis);
      }
    }
  }
}

bool HalTiltSensor::wasTiltedForward() {
  const bool val = _tiltForwardEvent;
  _tiltForwardEvent = false;
  return val;
}

bool HalTiltSensor::wasTiltedBack() {
  const bool val = _tiltBackEvent;
  _tiltBackEvent = false;
  return val;
}

bool HalTiltSensor::hadActivity() {
  const bool val = _hadActivity;
  _hadActivity = false;
  return val;
}

void HalTiltSensor::clearPendingEvents() {
  _tiltForwardEvent = false;
  _tiltBackEvent = false;
  _hadActivity = false;
  // Intentionally preserve _inTilt so a held tilt doesn't retrigger on next poll
}
