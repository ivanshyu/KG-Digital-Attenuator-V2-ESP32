#include "volume.h"
#include "relay_probe_test.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>
using namespace volume;

static void exhaust() {
  constexpr unsigned rsForIndex[] = {3,2,1,0,3,2,1,0,4,5,6,7,4,5,6,7};
  for (unsigned a=0;a<256;++a) for (unsigned b=0;b<256;++b) {
    const auto start = uint8_t(a);
    Ladder m{{start,start},{255,255}};
    Action x{};
    unsigned n=0, mask=0;
    bool removing=false;
    while (m.next(b,x)) {
      const unsigned i=x.index(), bit=1u << x.bit;
      assert(i<16 && !(mask & (1u<<i)) && x.bit == rsForIndex[i]);
      assert((i%8 >= 4) == (x.bank==1));
      assert((a^b)&bit);
      assert(x.insert == bool(b&bit));
      assert((x.side()==relay_probe::Side::B) == ((i<8)==bool(b&bit)));
      assert(!removing || !x.insert);
      removing = !x.insert;
      mask |= 1u<<i;
      m.commit(x);
      for (unsigned v : m.code) assert(v >= (a<b ? a : b));
      assert(++n<=16);
    }
    assert(m.at(b) && n==2u*__builtin_popcount(a^b));
  }
  puts("65536 level pairs: exact frame endpoints, balanced banks, delta count and order OK");
}

struct Trace : RelayTrace {
  uint32_t ms=UINT32_MAX-520;
  uint32_t nowMs() const { return ms + us/1000; }
  uint32_t lastEnd=0;
  bool pulsed=false;
  void select(bool active) {
    if (active && !commits && pulsed) assert(nowMs()-lastEnd >= offMs);
    RelayTrace::select(active);
  }
};
struct Rig {
  Controller c;
  Trace t;
  void tick(uint32_t dt=2,bool pressed=false,int steps=0) {
    t.ms+=dt;
    t.us=0;
    t.commits=0;
    c.tick(t,t.ms,pressed,steps);
    if (t.commits) {
      if (c.phase!=Phase::Fault) {
        assert(t.commits==4 && t.words[1] && !t.words[0] && !t.words[2] && !t.words[3]);
        assert(t.times[2]-t.times[1]>=12000 && t.times[2]-t.times[1]<=15000);
      }
      assert(t.words[t.commits-1]==0);
      t.pulsed=true;
      t.lastEnd=t.nowMs();
    }
    t.ms=t.nowMs();
  }
  void drain() {
    for(unsigned n=0;n<24 && c.busy();++n) tick(40);
    assert(c.phase==Phase::Ready && !c.busy());
    tick(40);
  }
  void tap() {
    tick(2,true); tick(40,true); tick(2,false); tick(40,false);
  }
  void boot() {
    tick(); tick(999); assert(!t.clocks);
    tick(1); assert(c.phase==Phase::Sync && c.pulses==1 && t.words[1]==(1u<<11)); // B5, DRV_D OUT4
    drain();
    assert(c.muted && c.syncCount==16 && c.ladder.at(255));
  }
};
static void testTurning() {
  TurnRate rate;
  uint32_t ms = UINT32_MAX - 90;
  uint8_t level = 100;
  for (int expected : {99,98,96,94,90,86}) {
    level=rate.turn(level,1,ms+=60);
    assert(level==expected);
  }
  assert(rate.turn(86,-1,ms+=5)==87);  // Reverse immediately.
  assert(rate.turn(87,-1,ms+=110)==88);
  assert(rate.turn(88,-1,ms+=110)==90);
  assert(rate.turn(90,-1,ms+=111)==91);
  for(int i=0;i<8;++i) assert(rate.turn(90,-1,ms+=150)==91);
  for(int i=0;i<5;++i) rate.turn(100,1,ms+=30);
  assert(rate.turn(23,1,ms+=30)==20);
  assert(rate.turn(20,1,ms+=30)==19);
  assert(rate.turn(1,1,ms+=30)==0);
  assert(rate.turn(0,1,ms+=30)==0);
  assert(rate.turn(254,-1,ms+=30)==255);
  assert(rate.turn(255,-1,ms+=30)==255);
  assert(rate.turn(100,4,ms+=500)==96);
  assert(rate.turn(96,1,ms+=20)==95);
  Rig r;
  r.c.start(100); r.boot();
  for(int i=0;i<6;++i) r.tick(20,false,1);
  assert(r.c.muted && r.c.level==86 && r.c.pulses==16);
  r.tap();
  r.tick(2,false,1);
  assert(!r.c.muted && r.c.level==85);
  r.drain();
  const auto before=r.c.pulses;
  r.tick(200);
  for(int i=0;i<6;++i) r.tick(20,false,-1);
  assert(r.c.level==99 && r.c.pulses==before);
  r.drain();
  assert(r.c.ladder.at(99));
  puts("Turn rate, rollover, reversal, fine zone, saturation, mute and merged target OK");
}
int main() {
  testRelayProbe();
  testTurning();
  exhaust();
  assert(atBoot(0)==80 && atBoot(79)==80 && atBoot(80)==80 && atBoot(127)==127);
  assert(atBoot(256)==100 && atBoot(255)==255);
  Rig r;
  r.c.start(2);
  assert(r.c.level==80);
  r.boot();
  r.tick(40,false,1);
  assert(r.c.level==79 && r.c.muted && r.c.pulses==16);
  r.tap(); r.drain();
  assert(r.c.ladder.at(79) && !r.c.muted);
  const auto n=r.c.pulses;
  r.tick(1,false,1); r.tick(10,false,1); r.tick(10,false,-1);
  r.tick(34); assert(r.c.pulses==n);
  r.tick(1); r.drain(); assert(r.c.ladder.at(78) && r.c.pulses==n+2);
  assert(!r.c.shouldSave(r.t.ms));
  r.tick(5000); assert(r.c.shouldSave(r.t.ms));
  r.c.saved(true); assert(!r.c.shouldSave(r.t.ms));
  r.tick(10,false,-500); r.drain(); assert(r.c.ladder.at(255));
  r.tick(10,false,500); r.tick(40);
  assert(r.c.busy());
  r.tap(); r.drain(); assert(r.c.muted && r.c.ladder.at(255));
  r.tick(20,false,-25); r.tap(); r.drain(); assert(r.c.ladder.at(25));
  // Change direction halfway through a two-bank update.
  r.tick(4,false,-8); r.tick(40); assert(r.c.busy());
  r.tick(2,false,10); r.drain(); assert(r.c.ladder.at(23));
  r.t.powered=false; r.tick();
  assert(r.c.phase==Phase::Waiting && r.c.muted && !r.c.ladder.known[0] && r.c.level==80);
  const auto pulses=r.c.pulses;
  r.t.powered=true;
  for(int i=0;i<120;++i) r.tick(20,true);
  r.tick(50); r.tick(50);
  assert(r.c.phase==Phase::Ready && r.c.muted && r.c.pulses==pulses+16);
  r.tap(); r.drain(); assert(r.c.ladder.at(80));
  r.t.failClock=r.t.clocks+55;
  r.tick(60,false,1); r.tick(40);
  assert(r.c.phase==Phase::Fault && r.c.error==Error::Pulse && !r.c.ladder.known[0]);
  const auto clocks=r.t.clocks;
  r.tap(); r.tick(3000,false,3);
  assert(r.t.clocks==clocks);
  Rig missing;
  missing.t.powered=false;
  missing.tick(5000); missing.tap();
  assert(!missing.t.clocks && missing.c.phase==Phase::Waiting);
  missing.t.powered=true;
  missing.tick(5); missing.tick(900);
  missing.t.powered=false; missing.tick(5);
  missing.t.powered=true; missing.boot();
  puts("Power loss, sync, rapid changes, mute, memory, timing, failures and boot guard OK");
}
