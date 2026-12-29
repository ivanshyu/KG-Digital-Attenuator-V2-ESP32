#pragma once
#include "relay_probe.h"
#include <cassert>

// Model four daisy-chained registers and separate latches at CS rising.
struct RelayTrace {
  bool powered = true, selected = false, high = false, din = false;
  uint32_t us = UINT32_MAX - 3000, shifted = 0, words[64]{}, times[64]{};
  unsigned commits = 0, clocks = 0, failClock = 0;
  uint32_t nowUs() const { return us; }
  void waitUs(unsigned delta) { us += delta; }
  bool idle() const { return powered && !selected && !high && !din; }
  bool matches(bool clk, bool data) const {
    return (selected || !powered) && clk == high && data == din &&
           !(clk && clocks == failClock);
  }
  bool selectedLow() const { return matches(false, false); }
  bool selectedHigh() const { return matches(true, false); }
  void data(bool value) { assert(selected && !high); din = value; }
  void clock(bool level) {
    assert(selected && high != level);
    high = level;
    if (high) { shifted = (shifted << 1) | din; ++clocks; }
  }
  void select(bool active) {
    assert(active != selected && !high && !din);
    selected = active;
    if (active) return;
    assert(commits < 64);
    assert((shifted & (shifted - 1)) == 0); // Zero or exactly one sink.
    words[commits] = shifted;
    times[commits++] = us;
  }
};

static void testAllTargets() {
  using namespace relay_probe;
  Test run;
  uint32_t covered = 0;
  for (unsigned i = 0; i < count; ++i) {
    RelayTrace bus;
    const uint32_t start = i * 12000;
    run.tick(bus, false, start, i ? 1 : 0);
    assert(run.index() == i && run.status == Status::Wait && !bus.commits);
    run.tick(bus, false, start+500);
    run.tick(bus, true, start+510);
    run.tick(bus, true, start+2510);
    run.tick(bus, false, start+3510, 1);
    run.tick(bus, false, start+3520, -2);
    assert(run.index() == i && run.status == Status::ReadyB && bus.commits == 4);
    run.tick(bus, true, start+3600);
    run.tick(bus, true, start+5600);
    run.tick(bus, false, start+5610);
    assert(run.status == Status::Done && run.sentCount() == i+1);
    assert(run.sentMask() == (1u << (i+1)) - 1);
    assert(bus.commits == 8 && bus.clocks == 256 && bus.idle());
    for (unsigned j = 0; j < 8; ++j) {
      if (j != 1 && j != 5) { assert(bus.words[j] == 0); continue; }
      const uint32_t word = bus.words[j];
      assert(word && !(covered & word));
      covered |= word;
      assert(word == frame(i, j == 1 ? Side::A : Side::B));
      const uint32_t width = bus.times[j+1] - bus.times[j];
      assert(width >= 12000 && width < 12020);
      assert(width == (j == 1 ? run.aUs : run.bUs));
      for (unsigned fail = 1; fail <= 128; ++fail) {
        RelayTrace bad;
        bad.failClock = fail;
        uint32_t us = 0;
        assert(!pulse(bad, i, j == 1 ? Side::A : Side::B, us));
        assert(bad.idle() && bad.commits && bad.words[bad.commits-1] == 0);
        for (unsigned k = 0; k < bad.commits; ++k)
          assert(!bad.words[k] || (fail > 64 && k == 1 && bad.words[k] == word));
      }
    }
  }
  assert(covered == UINT32_MAX);
  RelayTrace bus;
  run.tick(bus, false, 200000, 1);
  assert(!run.index() && run.sentMask() == 0xffff && !run.aUs && !run.bUs);
  run.tick(bus, false, 200010, -1);
  assert(run.index() == 15);
  run.tick(bus, false, 200510);
  run.tick(bus, true, 200600);
  run.tick(bus, true, 202600, -1); // Turning cancels A, holding longer cannot fire.
  run.tick(bus, true, 205600);
  assert(!bus.commits && run.index() == 15);
  run.tick(bus, false, 205610);
  run.tick(bus, true, 205700);
  run.tick(bus, true, 207700);
  run.tick(bus, false, 208700);
  run.tick(bus, true, 209000);
  run.tick(bus, true, 211000, 0, true); // Movement with no net displacement.
  run.tick(bus, true, 214000);
  assert(run.status == Status::ReadyB && bus.commits == 4);
  run.tick(bus, false, 214100);
  run.tick(bus, true, 214200);
  bus.failClock = 180;
  run.tick(bus, true, 216200);
  run.tick(bus, false, 216210, 1);
  assert(run.index() == 15 && run.status == Status::Fault);
  uint32_t us = 0;
  RelayTrace invalid;
  assert(!pulse(invalid, count, Side::A, us));
  assert(!pulse(invalid, 0, static_cast<Side>(9), us));
  assert(!invalid.clocks && !invalid.commits);
}

static void testRelayProbe() {
  testAllTargets();
  using namespace relay_probe;
  Test run;
  RelayTrace bus;
  bus.powered = false;
  run.tick(bus, false, 0);
  run.tick(bus, true, 4000);
  bus.powered = true;
  run.tick(bus, true, 4100);
  run.tick(bus, true, 7000);
  assert(run.status == Status::Wait && !bus.commits);
  run.tick(bus, false, 7100);
  run.tick(bus, true, 7200);
  run.tick(bus, false, 9199);
  assert(run.status == Status::ReadyA && !bus.commits);
  run.tick(bus, true, 9300);
  run.tick(bus, true, 11300);
  run.tick(bus, true, 20000);
  assert(run.status == Status::Release && bus.commits == 4 && bus.idle());
  run.tick(bus, false, 20100);
  assert(run.status == Status::ReadyB);
  run.tick(bus, true, 20200);
  run.tick(bus, true, 22200);
  run.tick(bus, true, 22205);
  run.tick(bus, true, 30200); // Same B hold cannot become a retry.
  assert(run.status == Status::Done && !run.retries);
  run.tick(bus, false, 30300);
  run.tick(bus, true, 30500);
  run.tick(bus, true, 33499);
  run.tick(bus, false, 33500); // Short retry is cancelled.
  assert(run.status == Status::Done && bus.commits == 8 && bus.idle());
  assert(bus.clocks == 8*32);
  for (unsigned i = 0; i < 8; ++i)
    assert(bus.words[i] == (i == 1 ? 1u : i == 5 ? 128u : 0u));
  assert(bus.times[2]-bus.times[1] == run.aUs && run.aUs >= 12000 && run.aUs < 12020);
  assert(bus.times[6]-bus.times[5] == run.bUs && run.bUs >= 12000 && run.bUs < 12020);

  run.tick(bus, true, UINT32_MAX - 999);
  run.tick(bus, true, 2000);
  run.tick(bus, true, 9000);
  assert(run.status == Status::RetryRelease && !run.retries && run.aUs && run.bUs);
  run.tick(bus, false, 9010);
  assert(run.status == Status::Wait && run.retries == 1 && !run.aUs && !run.bUs);
  run.tick(bus, false, 9020);
  run.tick(bus, false, 9519);
  assert(run.status == Status::Wait);
  run.tick(bus, false, 9520);
  assert(run.status == Status::ReadyA && bus.commits == 8 && bus.clocks == 256);
  run.tick(bus, true, 9600);
  run.tick(bus, true, 11600);
  run.tick(bus, false, 12600);
  run.tick(bus, true, 12700);
  run.tick(bus, true, 14700);
  assert(run.status == Status::Done && bus.commits == 16 && bus.idle());
  for (int i = 0; i < 8; ++i) assert(bus.words[8+i] == bus.words[i]);
  bus.powered = false;
  run.tick(bus, false, 15000);
  run.tick(bus, true, 15100);
  run.tick(bus, true, 18100);
  run.tick(bus, false, 18200);
  assert(run.status == Status::Wait && run.retries == 2 && bus.commits == 16);

  for (unsigned fault = 1; fault <= 128; ++fault) {
    Test f;
    RelayTrace b;
    b.failClock = fault;
    f.tick(b, false, 0);
    f.tick(b, false, 500);
    f.tick(b, true, 600);
    f.tick(b, true, 2600);
    assert(f.status == Status::Fault && b.idle() && b.commits);
    assert(!b.words[b.commits-1]);
    if (fault <= 64) assert(!b.words[1]);
    unsigned commits = b.commits;
    f.tick(b, false, 3000);
    f.tick(b, true, 3100);
    f.tick(b, true, 6200);
    f.tick(b, false, 6300);
    assert(f.status == Status::Fault && !f.retries && commits == b.commits);
  }
  Test drop;
  RelayTrace lost;
  drop.tick(lost, false, 0);
  drop.tick(lost, false, 500);
  drop.tick(lost, true, 600);
  lost.powered = false;
  drop.tick(lost, true, 2600);
  assert(drop.status == Status::Fault && !lost.commits);
  lost.powered = true;
  drop.tick(lost, false, 2700);
  drop.tick(lost, true, 2800);
  drop.tick(lost, true, 5900);
  assert(drop.status == Status::Fault);
  lost.powered = false;
  drop.tick(lost, false, 6000);
  drop.tick(lost, true, 6100);
  drop.tick(lost, true, 9100);
  assert(drop.status == Status::RetryRelease);
  drop.tick(lost, false, 9200);
  assert(drop.status == Status::Wait && !lost.clocks && drop.retries == 1);
  drop.status = Status::InitFailed;
  drop.tick(lost, false, 9300);
  drop.tick(lost, true, 9400);
  drop.tick(lost, true, 12400);
  drop.tick(lost, false, 12500);
  assert(drop.status == Status::InitFailed && !lost.clocks);
}
