#include "controls.h"
#include "scope_id.h"
#include "zero_frame.h"
#include "link_zero.h"
#include "relay_probe_test.h"
#include "stage_test.h"
#include <cassert>
#include <initializer_list>

static int rotate(Encoder &knob, std::initializer_list<int> samples) {
  int total = 0;
  for (int ab : samples) total += knob.update(ab);
  return total;
}

// Observe the same sequence used by the device, including CS and marker timing.
struct Trace {
  bool cs = true, data = false, clock = false;
  unsigned us = 0, rises = 0, markers = 0, latches = 0, lastRise = 0;
  void waitUs(unsigned delta) { us += delta; }
  void write(int pin, bool high) {
    if (pin == 39) {
      assert(cs && !clock && data != high);
      assert(us == (high ? 0u : 60u));
      data = high;
      markers += high;
    } else if (pin == 44) {
      assert(!data && !clock && high != cs);
      assert(us == (high ? 515u : 100u));
      if (high) { assert(rises == 32); ++latches; }
      cs = high;
    } else {
      assert(pin == 40 && !cs && !data && high != clock);
      if (high) {
        if (!rises) assert(us == 110);
        else assert(us - lastRise == (rises % 8 ? 10u : 35u));
        lastRise = us;
        ++rises;
      } else assert(us - lastRise == 5);
      clock = high;
    }
  }
};

struct LinkTrace {
  bool powered = false, selected = false, high = false, stuck = false;
  unsigned clocks = 0, commits = 0;
  bool idle() { return powered && !selected && !high; }
  bool selectedLow() { return selected && !high; }
  bool selectedHigh() { return selected && high && !stuck; }
  void select(bool active) {
    assert(active != selected && !high);
    selected = active;
    if (!active) { assert(clocks == 32); ++commits; }
  }
  void clock(bool level) {
    assert(selected && high != level);
    high = level;
    if (high) ++clocks;
  }
  void waitUs(unsigned) {}
  // Deliberately no method for setting DIN.
};

static void testLink(bool stuck) {
  using link_zero::Status;
  LinkTrace bus;
  bus.stuck = stuck;
  link_zero::Test run;
  run.tick(bus, false, 0);
  run.tick(bus, true, 3000);
  assert(run.status == Status::Wait && bus.clocks == 0);
  bus.powered = true;
  run.tick(bus, true, 4000);
  run.tick(bus, true, 8000);
  assert(run.status == Status::Wait);
  run.tick(bus, false, 8010);
  assert(run.status == Status::Ready);
  run.tick(bus, true, 8200);
  run.tick(bus, false, 10199);
  assert(bus.clocks == 0);
  run.tick(bus, true, 10200);
  bus.powered = false;
  run.tick(bus, true, 12200);
  assert(run.status == Status::Wait && !bus.clocks);
  bus.powered = true;
  run.tick(bus, false, 13000);
  run.tick(bus, false, 13299);
  assert(run.status == Status::Wait);
  run.tick(bus, false, 13300);
  run.tick(bus, true, 13400);
  run.tick(bus, true, 15399);
  assert(run.status == Status::Holding && !bus.clocks);
  run.tick(bus, true, 15400);
  run.tick(bus, false, 15500);
  run.tick(bus, true, 16000);
  run.tick(bus, true, 19000);
  assert(bus.clocks == 32 && bus.commits == 1 && bus.idle());
  assert(run.status == (stuck ? Status::Fault : Status::Sent));
}

static void testStages() {
  using namespace stage_test;
  constexpr unsigned expected[] = {0, 1, 3, 7, 15, 31, 63, 0};
  // Walk the whole menu, including the final 000, without the V2 attached.
  {
    Test run;
    RelayTrace bus;
    bus.powered = false;
    run.tick(bus, false, 0, 0, false);
    for (unsigned i = 0; i < 8; ++i) {
      run.tick(bus, false, 10+i*10, i ? 1 : 0, i != 0);
      assert(run.pos == i && run.code() == expected[i] && run.status == Status::Wait);
    }
    run.tick(bus, false, 90, 1, true);
    assert(run.pos == 7 && run.code() == 0);
    run.tick(bus, false, 100, -1, true);
    run.tick(bus, true, 120, 0, false);
    run.tick(bus, false, 220, 0, false);
    assert(run.menu == Menu::All && run.code() == 63);
    run.tick(bus, false, 240, 1, true);
    assert(run.code() == 64);
    run.tick(bus, true, 250, 0, false);
    run.tick(bus, false, 350, 0, false);
    assert(run.menu == Menu::Stages && run.code() == 64);
    run.tick(bus, true, 360, 0, false);
    run.tick(bus, false, 460, 0, false);
    assert(run.menu == Menu::Combo && run.pos == 0);
    run.tick(bus, true, 500, 0, false);
    bus.powered = true;
    run.tick(bus, true, 600, 0, false);
    run.tick(bus, true, 3600, 0, false);
    run.tick(bus, false, 3700, 0, false);
    assert(run.status == Status::Ready && run.menu == Menu::Combo && !bus.commits);
  }
  for (unsigned menu = 0; menu < 3; ++menu) {
    for (unsigned pos = 0; pos < (menu == 0 ? 8u : menu == 1 ? 256u : 9u); ++pos) {
      Test run;
      RelayTrace bus;
      uint32_t now = UINT32_MAX - 3500;
      auto tick = [&](unsigned ms, bool down, int step = 0) {
        now += ms;
        run.tick(bus, down, now, step, step != 0);
      };
      tick(0, true);
      tick(3000, true); // held during boot
      assert(run.status == Status::Wait);
      tick(10, false);
      for (unsigned tap = 0; tap < menu; ++tap) {
        tick(20, true);
        tick(100, false);
      }
      assert(run.menu == (menu == 0 ? Menu::Combo : menu == 1 ? Menu::All : Menu::Stages));
      if (pos) tick(10, false, pos);
      tick(10, false);
      tick(500, false);
      unsigned code = menu == 0 ? expected[pos] : menu == 1 ? pos : (pos ? 1u << (pos-1) : 0);
      assert(run.code() == code && run.status == Status::Ready);
      tick(10, true);
      tick(1999, true);
      assert(!bus.commits && run.status == Status::Hold);
      tick(1, true);
      assert(run.status == Status::Sending);
      for (unsigned i = 0; i < 16; ++i) {
        tick(249, false);
        assert(run.sent == i && bus.commits == i*4);
        tick(1, false);
        assert(bus.idle() && run.sent == i+1 && bus.commits == (i+1)*4);
        const unsigned rs = i < 8 ? 3-i%4 : 4+i%4;
        const bool useB = (i >= 8) != bool(code & (1u << rs));
        const unsigned offsets[] = {0,16,8,24};
        const unsigned bit = offsets[i/4] + (useB ? 7-i%4 : i%4);
        assert(bus.words[i*4+1] == (1u << bit));
        assert(!bus.words[i*4] && !bus.words[i*4+2] && !bus.words[i*4+3]);
        assert(run.lastUs >= 12000 && run.lastUs < 12020);
      }
      tick(3000, false);
      assert(run.status == Status::Sent && run.sent == 16);
      bus.powered = false;
      tick(3000, false);
      assert(run.status == Status::Sent && run.code() == code);
    }
  }
  for (unsigned failure = 0; failure < 4; ++failure) {
    Test run;
    RelayTrace bus;
    run.tick(bus, false, 0, 0, false);
    run.tick(bus, false, 500, 0, false);
    run.tick(bus, true, 600, 0, false);
    run.tick(bus, true, 2600, 1, true);
    run.tick(bus, true, 5100, 0, false);
    assert(run.pos == 0 && !bus.commits);
    run.tick(bus, false, 5700, 0, false);
    run.tick(bus, true, 5800, 0, false);
    run.tick(bus, true, 7800, 0, false);
    run.tick(bus, false, 8050, 0, false);
    assert(run.sent == 1);
    if (failure == 0) bus.powered = false;
    if (failure == 1) bus.failClock = bus.clocks + 44;
    run.tick(bus, failure == 2, 8300, 0, failure == 3);
    assert(run.sent == 1 && run.status == Status::Fault && !bus.words[bus.commits-1]);
    const unsigned n = bus.commits;
    bus.powered = true;
    run.tick(bus, false, 8500, 0, false);
    run.tick(bus, true, 8600, 0, false);
    run.tick(bus, true, 11700, 0, false);
    assert(run.status == Status::Fault);
    bus.powered = false;
    run.tick(bus, false, 12000, 0, false);
    run.tick(bus, true, 12100, 0, false);
    run.tick(bus, true, 15100, 0, false);
    run.tick(bus, false, 15200, 0, false);
    assert(run.status == Status::Wait && run.sent == 0 && n == bus.commits);
  }
}

int main() {
  testStages();
  testRelayProbe();
  testLink(false);
  testLink(true);
  Trace trace;
  zero_frame::send(trace);
  assert(trace.markers == 1 && trace.latches == 1 && trace.rises == 32);
  assert(trace.cs && !trace.data && !trace.clock);
  ScopeId probe;
  probe.update(false, 0);
  probe.update(true, 100);
  probe.update(false, 2099);
  assert(!probe.enabled);
  probe.update(true, 2200);
  probe.update(true, 4200);
  assert(probe.enabled);
  probe.update(false, 4250);
  assert(probe.enabled);
  probe.update(true, 4300);
  probe.update(true, 7500);
  assert(!probe.enabled); // A long stop press must not re-arm
  probe.update(false, 7550);
  probe.update(true, UINT32_MAX - 999);
  probe.update(true, 1000);
  assert(probe.enabled);
  probe.update(false, 180999);
  assert(probe.enabled);
  probe.update(false, 181000);
  assert(!probe.enabled);
  for (unsigned i = 0; i < 3; ++i) {
    int rising = 0, high = 0;
    for (unsigned t = 0; t < 1000; ++t) {
      const unsigned bit = 1u << i;
      if (ScopeId::levels(t) & bit) ++high;
      if (!(ScopeId::levels(t) & bit) && (ScopeId::levels(t+1) & bit)) ++rising;
    }
    assert(rising == (25 << i) && high == 500);
  }

  Encoder knob(3);
  assert(rotate(knob, {1, 0, 2, 3}) == -1);
  assert(rotate(knob, {2, 0, 1, 3}) == 1);
  assert(rotate(knob, {1, 3, 1, 1, 0, 1, 0, 2, 3}) == -1);
  assert(rotate(knob, {1, 0, 1, 3}) == 0);
  assert(rotate(knob, {1, 2, 3, 1}) == 0);
  assert(rotate(knob, {0, 2}) == -1);

  assert(knob.invalid == 1);
  // Turn through the full menu in both directions without driving a coil.
  Encoder dial(3);
  relay_probe::Test menu;
  RelayTrace bus;
  bus.powered = false;
  for (unsigned i = 1; i <= 16; ++i) {
    menu.tick(bus, false, i, rotate(dial, {2, 0, 1, 3}));
    assert(menu.index() == i % 16);
  }
  for (unsigned i = 1; i <= 16; ++i) {
    menu.tick(bus, false, 16+i, rotate(dial, {1, 0, 2, 3}));
    assert(menu.index() == 16-i);
  }
  assert(bus.clocks == 0 && bus.commits == 0);
  // Many completed steps, including reversals at a limit, before one GUI poll.
  Encoder fast(3);
  Rotation captured;
  for (int i = 0; i < 10000; ++i) {
    for (int ab : {2, 0, 1, 3}) captured.turn(fast.update(ab));
  }
  for (int ab : {1, 0, 2, 3}) captured.turn(fast.update(ab));
  TestState shown;
  shown.touches = 2;
  static_cast<Rotation &>(shown) = captured;
  assert(shown.level == 254 && shown.cw == 10000 && shown.ccw == 1);
  assert(shown.direction == -1 && shown.touches == 2 && !fast.invalid);
  for (int i = 0; i < 10000; ++i) {
    for (int ab : {1, 0, 2, 3}) captured.turn(fast.update(ab));
    for (int ab : {2, 0, 1, 3}) captured.turn(fast.update(ab));
  }
  assert(captured.level == 254 && captured.cw == 20000 && captured.ccw == 10001);
  assert(captured.direction == 1 && fast.invalid == 0);

  Button button;
  assert(!button.changed(true, 10));
  assert(!button.changed(false, 15));
  assert(!button.changed(true, 18));
  assert(!button.changed(true, 47));
  assert(button.changed(true, 48) && button.down);
  assert(!button.changed(true, 1000));
  assert(!button.changed(false, UINT32_MAX - 15));
  assert(button.changed(false, 14) && !button.down);

  TestState state;
  assert(state.level == 128 && !state.complete());
  for (int i = 0; i < 200; ++i) state.turn(1);
  assert(state.level == 255 && state.cw == 200);
  for (int i = 0; i < 300; ++i) state.turn(-1);
  assert(state.level == 0 && state.ccw == 300);
  ++state.presses;
  assert(!state.complete());
  ++state.touches;
  assert(state.complete());
}
