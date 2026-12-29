#pragma once
#include "link_zero.h"

// Bench only. Index 0 keeps the measured T8 pair. A = lower OUT number,
// B = higher OUT number. Neither letter implies polarity on another relay.
namespace relay_probe {
enum class Side : uint8_t { A, B };
struct Target {
  const char *id;
  const char *channels;
  unsigned rs;
  char driver;
  unsigned byteIndex; // DIN -> B (LSB), D, A, C (MSB)
  unsigned outA, outB;
};

// Top and bottom are both numbered from the component-side view.
// For this board revision only. See docs/bench.md for physical assignments.
constexpr Target targets[] = {
  {"T8", "I3 + I4", 3, 'B', 0, 1, 8},
  {"T7", "I3 + I4", 2, 'B', 0, 2, 7},
  {"T6", "I3 + I4", 1, 'B', 0, 3, 6},
  {"T5", "I3 + I4", 0, 'B', 0, 4, 5},
  {"T4", "I1 + I2", 3, 'A', 2, 1, 8},
  {"T3", "I1 + I2", 2, 'A', 2, 2, 7},
  {"T2", "I1 + I2", 1, 'A', 2, 3, 6},
  {"T1", "I1 + I2", 0, 'A', 2, 4, 5},
  {"B8", "I3 + I4", 4, 'D', 1, 1, 8},
  {"B7", "I3 + I4", 5, 'D', 1, 2, 7},
  {"B6", "I3 + I4", 6, 'D', 1, 3, 6},
  {"B5", "I3 + I4", 7, 'D', 1, 4, 5},
  {"B4", "I1 + I2", 4, 'C', 3, 1, 8},
  {"B3", "I1 + I2", 5, 'C', 3, 2, 7},
  {"B2", "I1 + I2", 6, 'C', 3, 3, 6},
  {"B1", "I1 + I2", 7, 'C', 3, 4, 5},
};
constexpr unsigned count = sizeof(targets) / sizeof(targets[0]);
static_assert(count == 16, "V2 has 16 relay pairs");

constexpr uint32_t frame(unsigned index, Side side) {
  if (index >= count || (side != Side::A && side != Side::B)) return 0;
  const Target &t = targets[index];
  const unsigned out = side == Side::A ? t.outA : t.outB;
  if (t.byteIndex >= 4 || out < 1 || out > 8 || t.outA == t.outB) return 0;
  return uint32_t{1} << (8 * t.byteIndex + out - 1);
}
enum class Status { Wait, ReadyA, HoldingA, Release, ReadyB, HoldingB, Done, Fault,
                    RetryRelease, InitFailed };
inline const char *label(Status s) {
  switch (s) {
    case Status::Wait: return "WAIT CS";
    case Status::ReadyA: return "A HOLD 2s";
    case Status::HoldingA: return "A HOLD...";
    case Status::Release: return "A SENT";
    case Status::ReadyB: return "B HOLD 2s";
    case Status::HoldingB: return "B HOLD...";
    case Status::Done: return "AB SENT";
    case Status::RetryRelease: return "RELEASE";
    case Status::InitFailed: return "GPIO ERROR";
    default: return "STOP";
  }
}

template<class Bus>
bool pulse(Bus &bus, unsigned index, Side side, uint32_t &duration) {
  duration = 0;
  const uint32_t word = frame(index, side);
  if (!word || (word & (word - 1))) return false;
  if (!link_zero::send(bus)) return false;
  bus.select(true);
  bus.waitUs(15);
  bool ok = bus.selectedLow();
  for (int bit = 31; bit >= 0 && ok; --bit) {
    const bool value = (word >> bit) & 1u;
    bus.data(value);
    bus.waitUs(3);
    if (!bus.matches(false, value)) { ok = false; break; }
    bus.clock(true);
    bus.waitUs(5);
    ok = bus.matches(true, value);
    bus.clock(false);
    bus.waitUs(5);
    ok &= bus.matches(false, value);
  }
  bus.data(false);
  bus.waitUs(5);
  ok &= bus.selectedLow();
  if (!ok) {
    // Flush the partial word before allowing a rising CS edge.
    for (int i = 0; i < 32; ++i) {
      bus.clock(true); bus.waitUs(5);
      bus.clock(false); bus.waitUs(5);
    }
  }
  bus.select(false);
  const uint32_t start = bus.nowUs();
  bus.waitUs(25);
  ok &= bus.idle();

  // Preload the OFF word immediately. Only a rising CS is needed to release.
  // No UI, allocations, serial I/O or waits for the user during a pulse.
  bus.select(true);
  bus.waitUs(15);
  ok &= bus.selectedLow();
  for (int i = 0; i < 32; ++i) {
    bus.clock(true); bus.waitUs(5);
    ok &= bus.selectedHigh();
    bus.clock(false); bus.waitUs(5);
    ok &= bus.selectedLow();
  }
  while (ok && bus.nowUs() - start < 12000u) {
    bus.waitUs(20);
    ok = bus.selectedLow();
  }
  bus.select(false);
  duration = bus.nowUs() - start;
  bus.waitUs(25);
  ok &= bus.idle();
  // Also send a second OFF word, including after a readback failure.
  const bool cleared = link_zero::send(bus);
  return ok && cleared && duration >= 12000u && duration <= 15000u;
}

class Test {
 public:
  Status status = Status::Wait;
  uint32_t aUs = 0, bUs = 0;
  unsigned retries = 0;

  unsigned index() const { return selected; }
  const Target &target() const { return targets[selected]; }
  uint16_t sentMask() const { return sent; }
  unsigned sentCount() const {
    unsigned n = 0;
    for (uint16_t mask = sent; mask; mask &= mask - 1) ++n;
    return n;
  }

  const char *hint() const {
    switch (status) {
      case Status::Fault: return "V2 OFF / HOLD 3s";
      case Status::Done: return "TURN NEXT   /   RETRY 3s";
      case Status::RetryRelease: return "RELEASE TO RETRY";
      case Status::InitFailed: return "CHECK GPIO";
      case Status::Wait:
      case Status::ReadyA: return "TURN TO SELECT";
      case Status::Release: return "RELEASE KNOB";
      case Status::ReadyB: return "SAME RELAY";
      default: return "HOLD STEADY";
    }
  }

  template<class Bus>
  void tick(Bus &bus, bool down, uint32_t now, int steps = 0, bool moved = false) {
    if (status == Status::InitFailed) return;
    if (status != Status::Wait && status != Status::Done && status != Status::Fault &&
        status != Status::RetryRelease && !bus.idle()) {
      status = Status::Fault;
      retryArmed = retryHeld = false;
      return;
    }
    // A turn during a hold cancels it. A fresh release is needed before
    // another hold. Never allow a selector change between A and B.
    if (steps || moved) {
      if (down) {
        blocked = true;
        retryArmed = retryHeld = false;
        if (status == Status::HoldingA) status = Status::ReadyA;
        if (status == Status::HoldingB) status = Status::ReadyB;
      } else if (!blocked && (status == Status::Wait || status == Status::ReadyA ||
                              status == Status::Done)) {
        const int next = int(selected) + steps % int(count);
        const unsigned i = unsigned(next + int(count)) % count;
        if (i != selected) {
          selected = i;
          aUs = bUs = 0;
          stable = retryArmed = retryHeld = false;
          status = Status::Wait;
        }
      }
    }
    if (!down) blocked = false;
    if (blocked) return;
    if (status == Status::RetryRelease) {
      if (!down) {
        ++retries;
        aUs = bUs = 0;
        stable = retryArmed = retryHeld = false;
        status = Status::Wait;
      }
      return;
    }
    if (status == Status::Fault || status == Status::Done) {
      // A held B button must never become a retry. STOP requires lost CS
      // bias with CLK and DIN low. This is not a supply voltage sensor.
      const bool allowed = bus.selectedLow() || (status == Status::Done && bus.idle());
      if (!allowed || !down) {
        retryArmed = allowed && !down;
        retryHeld = false;
      } else if (retryArmed) {
        if (!retryHeld) {
          retryHeld = true;
          since = now;
        } else if (now - since >= 3000) {
          status = Status::RetryRelease;
        }
      }
      return;
    }
    if (!bus.idle()) {
      if (status != Status::Wait) status = Status::Fault;
      stable = false;
      return;
    }
    if (!stable) { since = now; stable = true; }
    switch (status) {
      case Status::Wait:
        if (!down && now - since >= 500) status = Status::ReadyA;
        break;
      case Status::Release:
        if (!down && now - since >= 1000) status = Status::ReadyB;
        break;
      case Status::ReadyA:
      case Status::ReadyB:
        if (down) {
          since = now;
          status = status == Status::ReadyA ? Status::HoldingA : Status::HoldingB;
        }
        break;
      case Status::HoldingA:
      case Status::HoldingB: {
        const bool first = status == Status::HoldingA;
        if (!down) status = first ? Status::ReadyA : Status::ReadyB;
        else if (now - since >= 2000) {
          status = Status::Fault;
          if (pulse(bus, selected, first ? Side::A : Side::B, first ? aUs : bUs)) {
            if (!first) sent |= uint16_t(1u << selected);
            status = first ? Status::Release : Status::Done;
            since = now;
          }
        }
        break;
      }
      default: break;
    }
  }
 private:
  unsigned selected = 0;
  uint16_t sent = 0; // History of completed A+B transactions, not contact feedback.
  bool blocked = false;
  uint32_t since = 0;
  bool stable = false;
  bool retryArmed = false, retryHeld = false;
};
}
