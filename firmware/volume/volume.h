#pragma once
#include <stdint.h>
#include "controls.h"
#include "stage_test.h"

namespace volume {
// Positive half-dB attenuation. Only this board's tested mapping is supported.
constexpr uint8_t quiet = 255, bootLimit = 80, firstStart = 100;
constexpr uint32_t settleMs = 1000, offMs = 18, mergeMs = 35, saveMs = 5000;
constexpr uint8_t atBoot(unsigned saved) {
  return saved > 255 ? firstStart : saved < bootLimit ? bootLimit : uint8_t(saved);
}
enum class Phase { Waiting, Sync, Ready, Fault };
enum class Error { None, Pins, Pulse, Link, Task };

// Count consecutive same-direction intervals. A batch accumulated during a
// relay pulse counts as one speed sample so it cannot unlock a tier by itself.
struct TurnRate {
  uint32_t last = 0;
  int direction = 0;
  unsigned medium = 0, fast = 0;

  uint8_t turn(uint8_t level, int steps, uint32_t now) {
    if (!steps) return level;
    const int sign = steps > 0 ? 1 : -1;
    const uint32_t dt = now - last;
    if (sign != direction || dt > 110) medium = fast = 0;
    else {
      if (medium < 2) ++medium;
      if (dt > 60) fast = 0;
      else if (fast < 4) ++fast;
    }
    direction = sign;
    last = now;
    const int scale = fast >= 4 ? 4 : medium >= 2 ? 2 : 1;
    // An upward accelerated step stops at -10 dB. Above it use fine steps.
    const int fineZone = 20;
    if (steps >= level) return 0;
    if (steps <= int(level) - 255) return 255;
    if (steps > 0 && level - steps <= fineZone) return level - steps;
    const int next = level - steps * scale;
    if (steps > 0 && next < fineZone) return fineZone;
    return next > 255 ? 255 : uint8_t(next);
  }
};

struct Action {
  uint8_t bank, bit;
  bool insert;
  unsigned index() const {
    // RS0..3 on the top, RS4..7 on the bottom. Interleave the two stereo banks.
    return (bit < 4 ? 3 - bit : 8 + bit - 4) + 4 * bank;
  }
  relay_probe::Side side() const {
    return stage_test::direction(insert ? 255 : 0, index());
  }
};

// Maintain the last commanded bits independently for each bank. If the user
// changes direction mid-transition, re-plan from the actual emitted commands.
struct Ladder {
  uint8_t code[2]{}, known[2]{};
  bool at(uint8_t target) const {
    return known[0] == 255 && known[1] == 255 && code[0] == target && code[1] == target;
  }
  bool next(uint8_t target, Action &out) const {
    // Insert large weights first. An unknown bit is explicitly driven during sync.
    for (int bit = 7; bit >= 0; --bit) {
      for (uint8_t bank = 0; bank < 2; ++bank) {
        if ((target & ~(code[bank] & known[bank])) & (1 << bit)) {
          out = {bank, uint8_t(bit), true};
          return true;
        }
      }
    }
    // Release smaller weights first so the largest attenuation stays until last.
    for (uint8_t bit = 0; bit < 8; ++bit) {
      for (uint8_t bank = 0; bank < 2; ++bank) {
        if ((code[bank] & ~target) & (1 << bit)) {
          out = {bank, bit, false};
          return true;
        }
      }
    }
    return false;
  }
  void commit(Action a) {
    const uint8_t mask = 1u << a.bit;
    known[a.bank] |= mask;
    if (a.insert) code[a.bank] |= mask;
    else code[a.bank] &= ~mask;
  }
};

struct State {
  Phase phase = Phase::Waiting;
  Error error = Error::None;
  Ladder ladder;
  uint8_t level = firstStart;
  bool muted = true, memoryOK = true;
  unsigned pulses = 0, syncCount = 0;
  uint32_t duration = 0;
  uint8_t target() const { return muted ? quiet : level; }
  bool busy() const { return phase == Phase::Sync || (phase == Phase::Ready && !ladder.at(target())); }
};

class Controller : public State {
 public:
  void start(unsigned saved) {
    stored = saved;
    level = atBoot(saved);
  }
  void stop(Error e) {
    phase = Phase::Fault;
    error = e;
    muted = true;
    ladder = {};
  }
  // Only the control task calls this. No NVS, GUI or serial I/O inside a pulse.
  template<class Bus>
  void tick(Bus &bus, uint32_t now, bool pressed, int steps) {
    if (phase == Phase::Fault) return;
    button.changed(pressed, now);
    if (!bus.idle()) {
      if (!bus.selectedLow()) { stop(Error::Link); return; }
      if (phase != Phase::Waiting) {
        level = atBoot(level);
        phase = Phase::Waiting;
        muted = true;
        ladder = {};
        syncCount = 0;
      }
      stable = armed = tapping = false;
      rate = {};
      return;
    }
    if (phase == Phase::Waiting) {
      if (!stable) { stable = true; since = now; }
      if (now - since < settleMs) return;
      phase = Phase::Sync;
    }
    if (phase == Phase::Ready) {
      if (pressed || button.down || tapping) rate = {};
      // A key held through boot, a link loss, or sync cannot unmute.
      if (!armed) {
        if (!pressed && !button.down) armed = true;
      } else if (button.down) {
        if (!tapping) { tapAt = now; tapping = true; }
        if (steps) armed = tapping = false;
      } else if (tapping) {
        tapping = false;
        if (!steps && now - tapAt < 700) {
          muted = !muted;
          merging = false;
        }
      }
      if (steps && !pressed && !button.down) {
        level = rate.turn(level, steps, now);
        turnedAt = now;
        merging = true;
      }
      if (merging && now - turnedAt >= mergeMs) merging = false;
      if (merging && !muted) return;
    }
    if (cooling && now - lastOff < offMs) return;
    cooling = false;
    Action action{};
    if (!ladder.next(target(), action)) return;
    if (!relay_probe::pulse(bus, action.index(), action.side(), duration)) {
      stop(Error::Pulse);
      return;
    }
    lastOff = bus.nowMs();
    cooling = true;
    ladder.commit(action);
    ++pulses;
    if (phase == Phase::Sync) {
      ++syncCount;
      if (ladder.at(quiet)) phase = Phase::Ready;
    }
  }
  bool shouldSave(uint32_t now) const {
    return memoryOK && phase == Phase::Ready && !muted && ladder.at(level) &&
           !cooling && !merging && !button.down && level != stored && now - turnedAt >= saveMs;
  }
  void saved(bool ok) {
    memoryOK = ok;
    if (ok) stored = level;
  }
 private:
  unsigned stored = firstStart;
  bool stable = false, armed = false, tapping = false, merging = false, cooling = false;
  uint32_t since = 0, lastOff = 0, turnedAt = 0, tapAt = 0;
  Button button;
  TurnRate rate;
};
}
