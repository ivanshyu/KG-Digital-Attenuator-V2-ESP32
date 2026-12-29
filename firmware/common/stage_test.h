#pragma once
#include "relay_probe.h"

// The contacts are latched, with no position feedback. Always write a complete
// state, including after a power cycle. No automatic sweep or simultaneous sinks.
namespace stage_test {
enum class Menu { Combo, All, Stages };
// Final zero is a separate return-to-bypass check. Never wrap at the end.
constexpr uint8_t combo[] = {0, 1, 3, 7, 15, 31, 63, 0};
constexpr uint8_t stages[] = {0, 1, 2, 4, 8, 16, 32, 64, 128};
constexpr unsigned size(Menu m) {
  return m == Menu::Combo ? sizeof(combo)/sizeof(combo[0]) :
         m == Menu::Stages ? sizeof(stages)/sizeof(stages[0]) : 256;
}
constexpr unsigned codeAt(Menu m, unsigned pos) {
  return m == Menu::Combo ? combo[pos] : m == Menu::Stages ? stages[pos] : pos;
}
inline const char *name(Menu m) {
  return m == Menu::Combo ? "COMBO" : m == Menu::Stages ? "STAGES" : "ALL CODES";
}
constexpr relay_probe::Side direction(unsigned code, unsigned index) {
  // T8 A bypasses RS3. Bottom footprints mirror the coil endpoints AND
  // exchange which throw shorts RS. Bottom B is the predicted bypass.
  const unsigned rs = relay_probe::targets[index].rs;
  const bool attenuate = code & (1u << rs);
  return (attenuate != (rs >= 4)) ? relay_probe::Side::B : relay_probe::Side::A;
}

enum class Status { Wait, Ready, Hold, Sending, Sent, Fault, Retry, InitFailed };
inline const char *label(Status s) {
  switch (s) {
    case Status::Wait: return "WAIT CS";
    case Status::Ready: return "HOLD 2s";
    case Status::Hold: return "HOLD...";
    case Status::Sending: return "SENDING";
    case Status::Sent: return "16 SENT";
    case Status::Retry: return "RELEASE";
    case Status::InitFailed: return "GPIO ERROR";
    default: return "STOP";
  }
}

class Test {
 public:
  Status status = Status::Wait;
  unsigned pos = 0, sent = 0;
  Menu menu = Menu::Combo;
  uint32_t lastUs = 0;
  unsigned code() const { return codeAt(menu, pos); }
  const char *hint() const {
    switch (status) {
      case Status::Fault: return "V2 OFF / HOLD 3s";
      case Status::InitFailed: return "CHECK GPIO";
      case Status::Retry: return "RELEASE TO RESET";
      case Status::Hold: return "TURN TO CANCEL";
      case Status::Sending: return "TURN TO STOP";
      default: return menu == Menu::Combo ? "TAP FOR 256 CODES" :
                      menu == Menu::All ? "TAP FOR STAGES" : "TAP FOR COMBO";
    }
  }

  template<class Bus>
  void tick(Bus &bus, bool down, uint32_t now, int steps, bool moved) {
    const bool turn = moved || steps;
    const bool press = down && !previous;
    previous = down;
    if (status == Status::InitFailed) return;
    if (status == Status::Fault || status == Status::Retry) {
      if (!bus.selectedLow() || turn) {
        status = Status::Fault;
        retryHeld = false;
      } else if (status == Status::Retry) {
        if (!down) reset();
      } else if (!down) retryHeld = false;
      else if (press) { since = now; retryHeld = true; }
      else if (retryHeld && now - since >= 3000) status = Status::Retry;
      return;
    }
    if (status == Status::Sending) {
      // A release after the initial hold is expected. A new press or a turn
      // stops the batch before another coil can fire.
      if (press || turn || !bus.idle()) { fault(); return; }
      if (now - since < 250) return;
      if (!relay_probe::pulse(bus, sent, direction(code(), sent), lastUs)) {
        fault();
        return;
      }
      ++sent;
      since = now;
      if (sent == relay_probe::count) status = Status::Sent;
      return;
    }
    if (turn) {
      if (!down && status != Status::Hold) {
        const int limit = int(size(menu))-1;
        const int next = int(pos) + steps;
        pos = next < 0 ? 0u : unsigned(next > limit ? limit : next);
      }
      reset();
      return;
    }
    if (status == Status::Hold) {
      if (!bus.idle()) { fault(); return; }
      if (!down) {
        if (now - since < 500) toggle();
        reset();
      } else if (now - since >= 2000) {
        sent = lastUs = 0;
        status = Status::Sending;
        since = now;
      }
      return;
    }
    // Let the user browse all menus on USB alone or during CS settling.
    // A press started here cannot turn into an armed hold when CS rises.
    if (status == Status::Wait) {
      if (press) { tapPending = true; tapStart = now; }
      if (!down && tapPending) {
        tapPending = false;
        if (now - tapStart < 500) toggle();
      }
    }
    if (!bus.idle()) {
      if (status == Status::Ready) reset();
      stable = false;
      return;
    }
    if (!stable) { stable = true; since = now; }
    if (now - since < 500) return;
    if (status == Status::Wait && !down) status = Status::Ready;
    if (press && (status == Status::Ready || status == Status::Sent)) {
      since = now;
      status = Status::Hold;
    }
  }
 private:
  bool previous = true, stable = false, retryHeld = false, tapPending = false;
  uint32_t since = 0, tapStart = 0;
  void fault() { status = Status::Fault; retryHeld = false; }
  void reset() {
    status = Status::Wait;
    stable = retryHeld = tapPending = false;
    sent = lastUs = 0;
  }
  void toggle() {
    const unsigned old = code();
    menu = menu == Menu::Combo ? Menu::All :
           menu == Menu::All ? Menu::Stages : Menu::Combo;
    pos = 0;
    for (unsigned i = 0; i < size(menu); ++i) {
      if (codeAt(menu, i) == old) { pos = i; break; }
    }
  }
};
}
