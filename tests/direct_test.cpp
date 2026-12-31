#include "direct.h"
#include "volume.h"
#include <cassert>
#include <cstdio>
#include <string>

struct Store {
  std::string data;
  bool fail=false;
  bool isKey(const char *key) { assert(!strcmp(key,"direct")); return !data.empty(); }
  size_t getBytes(const char*,void *out,size_t n) {
    if(n!=data.size()) return 0;
    memcpy(out,data.data(),n);
    return n;
  }
  size_t putBytes(const char *key,const void *in,size_t n) {
    assert(!strcmp(key,"direct") && data.empty());
    if(fail) return 0;
    data.assign(static_cast<const char*>(in),n);
    return n;
  }
};
int main() {
  Store a,b;
  int draws=0;
  auto fill=[&](uint8_t *data,size_t n) {
    ++draws;
    for(size_t i=0;i<n;++i) data[i]=(i+draws)*13;
  };
  remote::DirectKey first,boot,second;
  assert(first.load(a,fill) && boot.load(a,fill) && draws==1);
  assert(!strcmp(first.ssid,boot.ssid) && !strcmp(first.password,boot.password));
  assert(strlen(first.ssid)==13 && !strncmp(first.ssid,"Volume-",7));
  assert(first.password[0]=='V' && strlen(first.password)==16);
  assert(!strpbrk(first.password,"IO01;:\\,"));
  assert(second.load(b,fill) && draws==2);
  assert(strcmp(first.ssid,second.ssid) && strcmp(first.password,second.password));
  a.data.pop_back();
  assert(!boot.load(a,fill) && !boot.ssid[0] && !boot.password[0] && draws==2);
  a.data.clear(); a.fail=true;
  assert(!boot.load(a,fill) && !boot.ssid[0] && !boot.password[0]);

  using namespace volume;
  Controller c;
  auto select=[&](Panel::Choice choice) {
    c.page=Page::Network;
    c.choice=choice;
    c.choose(1);
  };
  select(Panel::Choice::Direct);
  auto epoch=c.radioEpoch;
  c.approved=123456;
  select(Panel::Choice::Direct);
  assert(c.page==Page::Join && c.radioEpoch==epoch && c.approved==123456);
  select(Panel::Choice::Off);
  assert(!c.remote && !c.approved && c.radioEpoch!=epoch);
  c.hasProfile=true;
  select(Panel::Choice::Home);
  assert(c.lan && c.remote);
  select(Panel::Choice::Direct);
  assert(c.remote && !c.lan && c.page==Page::Join);
  puts("Direct credentials, read/write failures, session and mode transitions OK");
}
