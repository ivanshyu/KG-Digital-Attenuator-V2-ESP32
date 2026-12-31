#include "remote.h"
#include <cassert>
#include <cstdio>
#include <climits>
#include <initializer_list>

using namespace volume;

struct Bus {
  bool power=false;
  uint32_t now=0;
  Link sampleLink() const { return power?Link::Idle:Link::Low; }
  bool idle() const { return power; }
  bool selectedLow() const { return !power; }
  bool selectedHigh() const { return false; }
  bool matches(bool,bool) const { return false; }
  uint32_t nowMs()const {return now;}
  uint32_t nowUs()const {return 0;}
  void data(bool) {}
  void select(bool) {assert(false);}
  void waitUs(unsigned) {}
  void clock(bool) {}
};
int main() {
  Settings cfg;
  cfg.limit=95;
  cfg.startup=80;
  Controller c;
  c.start(153,cfg);
  assert(c.level==95 && c.muted);
  Bus bus;
  auto tick=[&](uint32_t ms,bool pressed=false,int n=0,Touch e={}){
    bus.now+=ms;
    c.tick(bus,bus.now,pressed,n,e);
  };
  auto click=[&](bool hold=false){
    tick(2,true);tick(40,true);
    if(hold)tick(820,true);
    tick(1);tick(40);
  };
  auto swipe=[&](Gesture g){tick(150,false,0,{g,0,0});};
  tick(1);
  click(true);
  assert(c.page==Page::Settings && c.muted);
  tick(10,false,1);
  click();
  assert(c.page==Page::Edit && c.item==Item::Limit);
  tick(20,false,-25);
  assert(c.level==120 && c.cfg.limit==120 && c.dirty);
  click();swipe(Gesture::Right);
  tick(2000);assert(c.settingsDue(bus.now));
  swipe(Gesture::Hold);
  assert(c.page==Page::Join && c.remote);
  swipe(Gesture::Tap); assert(c.page==Page::Open);
  remote::Session auth;
  const char *client="0123456789abcdef0123456789abcdef";
  assert(!remote::validKey("hello") && !remote::validKey(nullptr));
  assert(auth.start(client,123456));
  assert(!auth.start(client,654321) && !auth.matches("wrong"));
  assert(c.request(auth.challenge,bus.now));
  swipe(Gesture::Tap);auth.check(c,c.approved);
  assert(!auth.paired && !auth.challenge && !c.approved);
  swipe(Gesture::Hold);assert(c.request(123456,bus.now));tick(30000);
  assert(!c.challenge && !c.approved && c.home());
  swipe(Gesture::Hold);
  assert(auth.start(client,345678) && c.request(auth.challenge,bus.now));
  click();auth.check(c,c.approved);
  assert(auth.paired && auth.matches(client) && c.home() && c.muted);
  auto apply=[&](Op op,int arg=0){return c.apply({op,arg,c.revision},bus.now);};
  assert(!apply(Op::Unmute));
  bus.power=true;c.phase=Phase::Ready;c.ladder={{255,255},{255,255}};
  const auto rev=c.revision;
  assert(!apply(Op::Set,119));
  assert(apply(Op::Set,131) && c.muted && c.target()==255);
  assert(!c.apply({Op::Unmute,0,rev},bus.now));
  assert(apply(Op::Unmute) && c.target()==131);
  assert(apply(Op::Dim) && c.target()==171 && c.level==131);
  assert(apply(Op::Restore) && c.target()==131);
  assert(apply(Op::Set,245) && apply(Op::Dim) && c.target()==255);
  assert(apply(Op::Mute) && apply(Op::Restore) && c.muted);
  tick(1,true);tick(40,true);
  assert(apply(Op::Mute));
  tick(1,false);tick(40,false);
  assert(c.muted);
  assert(apply(Op::Recall,2) && c.level==120 && c.muted);
  assert(!apply(Op::Recall,3) && !apply(Op::Theme,6));
  c.interact(bus.now,255,{},false,false);
  assert(c.level==120);
  swipe(Gesture::Up);assert(c.page==Page::Presets && !apply(Op::Set,140));
  tick(20,false,1);swipe(Gesture::Hold);
  assert(c.home() && c.cfg.preset[1]==120);
  assert(apply(Op::Set,140));
  swipe(Gesture::Up);click();assert(c.level==120 && c.muted);
  swipe(Gesture::Left);assert(c.cfg.theme==1);
  swipe(Gesture::Right);assert(c.cfg.theme==0);
  swipe(Gesture::Down);assert(c.dim);swipe(Gesture::Down);assert(!c.dim);
  swipe(Gesture::Double);assert(c.asleep);swipe(Gesture::Tap);assert(!c.asleep);
  c.cfg.theme=5;tick(5001);assert(c.asleep);
  click();assert(!c.asleep && c.muted);
  c.setDim(true,bus.now);
  click(true);c.item=Item::Pure;click();
  assert(c.dim);
  assert(c.pure && !c.remote && !apply(Op::Set,155));
  auth.check(c,c.approved);assert(!auth.paired);
  click(true);assert(!c.pure && c.home() && c.muted);
  assert(c.dim);
  c.muted=false;
  const auto attenuated=c.target();
  c.item=Item::Pure;
  c.page=Page::Settings;
  c.choose(bus.now);
  assert(!c.muted && c.target()==attenuated && c.dim);
  c.interact(bus.now,0,{},false,true);
  assert(c.home() && !c.pure && c.target()==attenuated);
  c.asleep=true;
  c.interact(bus.now,0,{},true,false);
  assert(c.muted && !c.asleep);
  bus.power=false;tick(5);
  assert(!c.remote && c.muted && !c.ladder.known[0]);
  for(int cap=0;cap<=254;++cap) {
    Settings option; option.limit=cap;
    Controller trial;
    trial.start(153,option);
    trial.phase=Phase::Ready;trial.remote=true;
    for(int n=0;n<256;++n) {
      const bool allowed=trial.apply({Op::Set,n,trial.revision},123);
      assert(allowed==(n>=cap) && trial.level>=cap && trial.muted);
    }
    trial.interact(500,255,{},false,false);
    assert(trial.level==cap);
    trial.interact(501,-255,{},false,false);
    assert(trial.level==255);
  }
  Command command;
  for(auto bad:{"","set 0","set -1 0","restore 2 1","set 256 5","set 0 4294967296",
                "unmute","theme 6 1","theme 1 1x","recall 3 1","mute 0 0 "})
    assert(!remote::parse(bad,command));
  assert(remote::parse("set 255 4294967295",command) && command.revision==UINT32_MAX);
  Tracker tr;
  tr.sample(true,0,0,UINT32_MAX-30);
  tr.sample(true,0,-120,80);
  assert(tr.sample(false,0,0,130).gesture==Gesture::Up);
  tr.sample(true,0,0,500);tr.sample(true,5,2,1401);
  assert(tr.sample(false,0,0,1500).gesture==Gesture::Hold);
  for(int t:{1600,1800}) {
    tr.sample(true,0,0,t);
    assert(tr.sample(false,0,0,t+60).gesture==(t==1600?Gesture::Tap:Gesture::Double));
  }
  puts("Panel, pairing, gesture timing, settings, presets, power loss, mute and command guards OK");
}
