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
  unsigned samples=0;
  bool riseOnRead=false;
  Link sampleLink() {
    ++samples;
    const Link sample=high||din?Link::Invalid:powered?Link::Idle:Link::Low;
    if(riseOnRead) { powered=true; riseOnRead=false; }
    return sample;
  }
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
static void testLink() {
  // All combinations in GPIO_IN1, with unrelated pins at either extreme.
  for(unsigned bits=0;bits<8;bits++) for(uint32_t other:{0u,~0x1180u}) {
    const bool cs=bits&4, clk=bits&2, din=bits&1;
    uint32_t pins=other | (uint32_t(cs)<<12) | (uint32_t(clk)<<8) | (uint32_t(din)<<7);
    assert(LinkPins::classify(pins)==(clk||din?Link::Invalid:cs?Link::Idle:Link::Low));
    for(bool high:{false,true}) for(bool data:{false,true})
      assert(LinkPins::selected(pins,high,data)==(!cs && clk==high && din==data));
  }
  Rig edge;
  edge.t.powered=false; edge.t.riseOnRead=true;
  edge.tick();
  assert(edge.t.samples==1 && edge.t.powered && edge.c.phase==Phase::Waiting && !edge.t.clocks);
  edge.boot();

  for(bool clk:{false,true}) {
    Rig r;
    r.c.start(92); r.c.level=5;
    r.c.hasProfile=true;
    r.c.switchNetwork(true,true);
    r.c.page=Page::Home;
    const unsigned epoch=r.c.radioEpoch;
    r.t.high=clk; r.t.din=!clk;
    r.tick();
    assert(r.c.phase==Phase::Fault && r.c.error==Error::Link && r.c.muted && !r.c.remote);
    assert(!r.c.apply({Op::Unmute,0,r.c.revision},r.t.ms));
    r.t.high=r.t.din=false;
    r.tick(2000); r.tick(1,true); r.tick(40,true); r.tick(2500,true);
    assert(r.c.retry==Retry::Blocked); // CS still high.
    r.t.powered=false;
    r.tick(3500,true);
    assert(r.c.retry==Retry::Blocked); // Already held before power down.
    auto ready=[&](){
      r.tick(1);r.tick(40);r.tick(999);
      assert(r.c.phase==Phase::Fault && r.c.retry==Retry::Blocked);
      r.tick(1);
      assert(r.c.retry==Retry::Ready && !r.t.clocks);
    };
    auto hold=[&](){
      r.tick(1,true);r.tick(40,true);
      assert(r.c.retry==Retry::Holding);
    };
    ready();hold();r.tick(1999,true);r.tick(1); // Short press.
    ready();hold();r.tick(900,true,1); // Rotation.
    ready();hold();r.t.powered=true;r.tick(2000,true); // CS returns mid-hold.
    assert(r.c.retry==Retry::Blocked);
    r.t.powered=false;
    ready();hold();r.tick(2000,true);
    assert(r.c.retry==Retry::Release && r.c.phase==Phase::Fault);
    r.t.din=true;r.tick();r.t.din=false; // Bad line during release.
    ready();r.t.ms=UINT32_MAX-800;hold();r.tick(2000,true);r.tick(100,true);
    assert(!r.t.clocks && r.c.phase==Phase::Fault && r.c.retry==Retry::Release);
    r.tick(1);assert(r.c.phase==Phase::Fault);
    r.tick(40);
    assert(r.c.phase==Phase::Waiting && r.c.muted && r.c.error==Error::None);
    assert(!r.t.clocks && !r.c.pulses && r.c.syncCount==0 && r.c.level==bootLimit);
    assert(r.c.radioEpoch!=epoch && r.c.lan && r.c.home() && r.c.remote && !r.c.approved);
    r.t.powered=true;r.boot();
    assert(r.c.muted && r.c.pulses==16);
  }
  for(Error err:{Error::Pins,Error::Pulse,Error::Task}) {
    Rig r;
    r.c.stop(err); r.t.powered=false;
    r.tick();r.tick(1500);r.tick(1,true);r.tick(40,true);r.tick(3000,true);r.tick();r.tick(40);
    assert(r.c.phase==Phase::Fault && r.c.error==err && !r.t.samples && !r.t.clocks);
  }
  puts("Atomic CS edge, GPIO truth table, fault lockout, guarded retry and muted resync OK");
}

int main() {
  testLink();
  testRelayProbe();
  testTurning();
  Rig phone;
  phone.c.start(153); phone.boot();
  phone.c.remote=true;
  auto phoneCmd=[&](Op op,int value=0) {
    assert(phone.c.apply({op,value,phone.c.revision},phone.t.ms));
  };
  phoneCmd(Op::Set,95); phone.drain();
  assert(phone.c.ladder.at(255));
  phoneCmd(Op::Unmute); phone.drain();
  assert(phone.c.ladder.at(95));
  phoneCmd(Op::Dim); phone.drain();
  assert(phone.c.ladder.at(135) && phone.c.level==95);
  phoneCmd(Op::Restore); phone.tick(40);
  phoneCmd(Op::Mute); phone.drain();
  assert(phone.c.ladder.at(255));
  phoneCmd(Op::Recall,1); phoneCmd(Op::Unmute); phone.drain();
  assert(phone.c.ladder.at(90));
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
