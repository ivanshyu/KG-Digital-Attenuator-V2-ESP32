#pragma once
#include <stdint.h>

// One all-zero word per deliberate hold. No arbitrary data or marker.
// CS is open drain, externally biased from the powered V2 board.
namespace link_zero {
enum class Status { Wait, Ready, Holding, Sent, Fault };
inline const char *label(Status state) {
  switch (state) {
    case Status::Wait: return "WAIT CS";
    case Status::Ready: return "HOLD 2s";
    case Status::Holding: return "HOLD...";
    case Status::Sent: return "SENT 32";
    default: return "STOP";
  }
}

template<class Bus>
bool send(Bus &bus) {
  if (!bus.idle()) return false;
  bus.select(true);
  bus.waitUs(15);
  bool ok = bus.selectedLow();
  // Complete the zero frame even on a readback mismatch. DIN is fixed low.
  for (int i = 0; i < 32; ++i) {
    bus.clock(true);
    bus.waitUs(5);
    ok &= bus.selectedHigh();
    bus.clock(false);
    bus.waitUs(5);
    ok &= bus.selectedLow();
  }
  bus.select(false);
  bus.waitUs(25);
  return ok && bus.idle();
}

class Test {
 public:
  Status status = Status::Wait;
  template<class Bus>
  void tick(Bus &bus, bool down, uint32_t now) {
    if (status == Status::Fault || status == Status::Sent) return;
    if (!bus.idle()) {
      status = Status::Wait;
      stable = false;
      return;
    }
    if (!stable) {
      stable = true;
      since = now;
    }
    if (status == Status::Wait) {
      if (!down && now - since >= 300) status = Status::Ready;
    } else if (!down) {
      status = Status::Ready;
    } else if (status == Status::Ready) {
      status = Status::Holding;
      since = now;
    } else if (now - since >= 2000) {
      status = send(bus) ? Status::Sent : Status::Fault;
    }
  }
 private:
  bool stable = false;
  uint32_t since = 0;
};
}
