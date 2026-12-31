#pragma once
#include "volume.h"
#include <stdio.h>

namespace remote {
// Separate NVS blob, independent of the v1.4 audio settings layout.
struct Profile {
  char ssid[33]{}, password[64]{};
  uint8_t resume=0;
  bool valid() const {
    size_t n=strnlen(ssid,sizeof(ssid)), m=strnlen(password,sizeof(password));
    return n && n<sizeof(ssid) && m>=8 && m<sizeof(password) && resume<=1;
  }
};
inline int nibble(char c) {
  return c>='0' && c<='9'?c-'0':c>='a' && c<='f'?10+c-'a':-1;
}
inline bool decode(const char *src,size_t len,char *dest,size_t size) {
  if(!len || len%2 || len/2>=size) return false;
  for(size_t i=0;i<len;i+=2) {
    int a=nibble(src[i]), b=nibble(src[i+1]);
    if(a<0 || b<0 || (a==0 && b==0)) return false;
    *dest++=char(16*a+b);
  }
  *dest=0;
  return true;
}
inline bool parseProfile(const char *hex,Profile &p) {
  const char *sep=strchr(hex,' ');
  p={}; p.resume=1;
  return sep && decode(hex,sep-hex,p.ssid,sizeof(p.ssid)) &&
    decode(sep+1,strlen(sep+1),p.password,sizeof(p.password)) && p.valid();
}
inline bool allowedHost(const char *host,const char *ip,bool named) {
  char explicitPort[24];
  snprintf(explicitPort,sizeof(explicitPort),"%s:80",ip);
  return (*ip && (!strcmp(host,ip) || !strcmp(host,explicitPort))) ||
    (named && (!strcmp(host,"volume.local") || !strcmp(host,"volume.local:80")));
}

// Called only by setup and the relay service between pulses.
struct Profiles {
  Profile stored;
  template<class Store>
  void load(volume::Controller &c,Store &db) {
    if(!c.memoryOK || !db.isKey("router")) return;
    if(db.getBytes("router",&stored,sizeof(stored))!=sizeof(stored) || !stored.valid()) {
      stored={}; c.storageError=true; c.hasProfile=true; // Allow physical erase.
      return;
    }
    c.hasProfile=true;
    if(stored.resume && c.phase!=volume::Phase::Fault) {
      c.switchNetwork(true,true);
      c.page=volume::Page::Home; // Never open pairing on boot.
    }
  }
  template<class Store>
  bool write(volume::Controller &c,Store &db,const Profile &next) {
    if(!next.valid() || !c.memoryOK || db.putBytes("router",&next,sizeof(next))!=sizeof(next)) {
      c.storageError=true; ++c.revision;
      return false;
    }
    stored=next;
    c.storageError=false; c.hasProfile=true;
    return true;
  }
  template<class Store>
  void maintain(volume::Controller &c,Store &db) {
    if(!c.flashIdle()) return;
    if(c.eraseProfile) {
      c.eraseProfile=false;
      if(c.memoryOK && db.remove("router")) {
        stored={}; c.hasProfile=c.storageError=false;
      } else c.storageError=true;
      ++c.revision;
    } else if(stored.valid() && !c.storageError && stored.resume!=c.autoHome) {
      Profile next=stored;
      next.resume=c.autoHome;
      write(c,db,next);
    }
  }
};
}
