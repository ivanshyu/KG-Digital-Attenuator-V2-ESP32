#pragma once
#include "volume.h"
#include "trust.h"
#include <stdio.h>

namespace remote {
using namespace volume;
struct Radio {
  char ssid[16]{}, password[20]{};
  bool ready=false, failed=false, station=false, named=false;
  char ip[16]="192.168.4.1";
  int rssi=0;
  uint8_t clients=0, leases=0;
  uint16_t lastDisconnect=0;
  bool verified=false;
};
struct Packet { Command cmd; uint32_t challenge=0, at=0, id=0, epoch=0; PublicKey device{}; };

inline bool validKey(const char *s) {
  if(!s || strlen(s)!=32) return false;
  for(;*s;++s) if(!(*s>='0' && *s<='9') && !(*s>='a' && *s<='f')) return false;
  return true;
}
inline bool number(const char *&p,uint32_t &v) {
  if(*p<'0' || *p>'9') return false;
  v=0;
  while(*p>='0' && *p<='9') {
    unsigned digit=*p++-'0';
    if(v>(UINT32_MAX-digit)/10) return false;
    v=v*10+digit;
  }
  return true;
}
// Format: verb, numeric argument, last observed revision. No queued toggles.
inline bool parse(const char *body, Command &out) {
  const char *p=strchr(body,' ');
  if(!p || p==body || p-body>7) return false;
  struct Entry { const char *name; Op op; unsigned max; };
  constexpr Entry entries[]={{"set",Op::Set,255},{"mute",Op::Mute,0},
    {"unmute",Op::Unmute,0},{"dim",Op::Dim,0},{"restore",Op::Restore,0},
    {"recall",Op::Recall,2},{"theme",Op::Theme,5}};
  for(auto e:entries) {
    if(strlen(e.name)!=size_t(p-body) || strncmp(body,e.name,p-body)) continue;
    ++p;
    uint32_t n,r;
    if(!number(p,n) || n>e.max || *p++!=' ' || !number(p,r) || *p) return false;
    out={e.op,int(n),r};
    return true;
  }
  return false;
}
struct Session {
  char client[33]{};
  uint32_t challenge=0;
  bool paired=false;
  PublicKey owner{};
  void reset() { *this={}; }
  bool matches(const char *key) const { return validKey(key) && !strcmp(client,key); }
  bool start(const char *key,uint32_t code,PublicKey device={}) {
    if(paired || challenge || !validKey(key) || !code) return false;
    memcpy(client,key,33);
    owner=device;
    challenge=code;
    return true;
  }
  void check(const State &s,uint32_t confirmed) {
    if(!s.remote || s.pure || s.phase==Phase::Fault) { reset(); return; }
    if(!challenge) return;
    if(confirmed==challenge) { paired=true; challenge=0; }
    else if(s.challenge!=challenge) reset();
  }
};

inline int status(char *out,size_t len,const State &s) {
  const char *phase=s.phase==Phase::Ready?"ready":s.phase==Phase::Sync?"sync":
                    s.phase==Phase::Fault?"fault":"waiting";
  return snprintf(out,len,
      "{\"phase\":\"%s\",\"revision\":%lu,\"code\":%u,\"target\":%u,"
      "\"mute\":%u,\"dim\":%u,\"busy\":%u,\"home\":%u,\"limit\":%u,"
      "\"theme\":%u,\"presets\":[%u,%u,%u]}",
      phase,(unsigned long)s.revision,unsigned(s.level),unsigned(s.target()),
      unsigned(s.muted),unsigned(s.dim),unsigned(s.busy()),unsigned(s.home()),unsigned(s.cfg.limit),
      unsigned(s.cfg.theme),unsigned(s.cfg.preset[0]),unsigned(s.cfg.preset[1]),unsigned(s.cfg.preset[2]));
}
}
