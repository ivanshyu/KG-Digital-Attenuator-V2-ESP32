#pragma once
#include <stdint.h>

// Identification on the detached panel only. Times are in milliseconds.
// GPIO40, GPIO39 and GPIO44 use bits 0, 1 and 2 respectively.
struct ScopeId {
  static constexpr uint32_t holdMs = 2000, durationMs = 180000;
  static uint8_t levels(uint32_t ms) {
    return ((ms / 20) & 1) | (((ms / 10) & 1) << 1) | (((ms / 5) & 1) << 2);
  }

  bool enabled = false;
  void update(bool down, uint32_t now) {
    if (down && !wasDown) {
      started = now;
      armed = !enabled;
      enabled = false; // a new press during a run stops it
    }
    if (!down) armed = false;
    if (armed && now - started >= holdMs) {
      armed = false;
      enabled = true;
      started = now;
    }
    if (enabled && now - started >= durationMs) enabled = false;
    wasDown = down;
  }

 private:
  uint32_t started = 0;
  bool armed = false, wasDown = false;
};
