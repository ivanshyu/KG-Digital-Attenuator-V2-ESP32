#include "home_wifi.h"
#include <cassert>
#include <iostream>
#include <string>
using namespace remote;
using namespace volume;
struct Database {
  Profile value;
  bool exists=false, fail=false;
  int writes=0;
  bool isKey(const char*) { return exists; }
  size_t getBytes(const char*, Profile *out,size_t n) { *out=value; return n; }
  size_t putBytes(const char*, const Profile *in,size_t n) {
    if(fail) return 0;
    value=*in; exists=true; ++writes; return n;
  }
  bool remove(const char*) { if(fail)return false; exists=false; value={}; return true; }
};
int main() {
  Profile p;
  assert(parseProfile("4120262042 612b255c20232062",p));
  assert(!strcmp(p.ssid,"A & B") && !strcmp(p.password,"a+%\\ # b"));
  auto max=std::string(64,'4')+" "+std::string(126,'3');
  assert(parseProfile(max.c_str(),p));
  assert(!parseProfile(("11"+max).c_str(),p));
  assert(!parseProfile((max+"11").c_str(),p));
  for(const char *s:{""," 1234567890abcdef","61 1234","61 11yy567890abcdef",
      "0061 1234567890abcdef","61 001234567890abcdef","61 1234567890abcdef ","6 1234567890abcdef"})
    assert(!parseProfile(s,p));
  const char *ip="192.168.1.23";
  assert(allowedHost(ip,ip,false) && allowedHost("192.168.1.23:80",ip,true));
  assert(allowedHost("volume.local",ip,true) && allowedHost("volume.local:80",ip,true));
  assert(!allowedHost("volume.local",ip,false));
  for(const char *bad:{"192.168.4.1","volume.local.evil","192.168.1.23:81","localhost",""})
    assert(!allowedHost(bad,ip,true));

  Database db;
  Profiles profiles;
  Controller c;
  profiles.load(c,db);
  assert(!c.remote && !c.hasProfile && !c.canProvision());
  c.interact(1,0,{Gesture::Hold},false,false);
  assert(c.remote && !c.lan && !c.canProvision());
  c.interact(2,0,{Gesture::Right},false,false);
  assert(c.canProvision());
  c.muted=false; assert(!c.canProvision()); c.muted=true;
  assert(parseProfile("4142 3132333435363738",p));
  db.fail=true;
  assert(!profiles.write(c,db,p) && !c.hasProfile && c.storageError);
  db.fail=false;
  assert(profiles.write(c,db,p));
  c.switchNetwork(true,true);
  assert(c.lan && !c.canProvision() && c.page==Page::Open);
  Controller boot;
  profiles.load(boot,db);
  assert(boot.home() && boot.muted && boot.remote && boot.lan && !boot.pairing());
  assert(!boot.request(123456,3));
  boot.interact(4,0,{Gesture::Hold},false,false);
  assert(boot.request(123456,5));
  boot.interact(6,0,{},true,false);
  assert(boot.approved==123456);
  auto select=[&](Panel::Choice option){
    boot.interact(7,0,{},false,true);
    boot.interact(8,0,{},true,false);
    assert(boot.page==Page::Network);
    boot.interact(9,int(option)-int(boot.choice),{},false,false);
    boot.interact(10,0,{},true,false);
    profiles.maintain(boot,db);
  };
  select(Panel::Choice::Off);
  assert(!boot.approved && !boot.remote && !db.value.resume && db.exists);
  Controller off;
  profiles.load(off,db);
  assert(!off.remote && off.hasProfile);
  select(Panel::Choice::Home);
  assert(boot.lan && db.value.resume);
  boot.interact(11,0,{Gesture::Right},false,false);
  boot.page=Page::Settings; boot.item=Item::Pure; boot.choose(12);
  profiles.maintain(boot,db);
  assert(!db.value.resume && !boot.remote && boot.pure);
  boot.interact(13,0,{},false,true);
  select(Panel::Choice::Forget);
  assert(boot.page==Page::Forget && db.exists);
  boot.interact(14,0,{Gesture::Tap},false,false);
  assert(boot.page==Page::Network && db.exists);
  boot.interact(15,0,{},true,false);
  boot.interact(16,0,{},false,true);
  profiles.maintain(boot,db);
  assert(!db.exists && !boot.hasProfile && !boot.remote && boot.muted && !boot.pulses);
  std::cout<<"Home profile bounds, host checks, muted setup, boot, Off, Pure and physical erase OK\n";
}
