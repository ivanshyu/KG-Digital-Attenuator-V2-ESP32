#pragma once
#include "home_wifi.h"

namespace remote {
struct PublicKey {
  uint8_t data[65]{};
  bool present() const { return data[0]==4; }
};
inline bool readHex(const char *hex,size_t bytes,uint8_t *out) {
  for(size_t i=0;i<bytes;i++) {
    int a=nibble(hex[2*i]),b=nibble(hex[2*i+1]);
    if(a<0 || b<0) return false;
    out[i]=(a<<4)|b;
  }
  return true;
}
// Only public keys are stored on the controller. Oldest first.
struct TrustList {
  uint8_t count=0;
  PublicKey keys[4]{};
  template<class Store> bool load(Store &db) {
    *this={};
    if(!db.isKey("devices")) return true;
    TrustList saved{};
    if(db.getBytes("devices",&saved,sizeof(saved))!=sizeof(saved) || saved.count>4) return false;
    for(unsigned i=0;i<saved.count;++i) if(!saved.keys[i].present()) return false;
    *this=saved;
    return true;
  }
  template<class Store> bool add(Store &db,const PublicKey &key) {
    if(!key.present()) return false;
    for(unsigned i=0;i<count;++i) if(!memcmp(key.data,keys[i].data,65)) return true;
    auto next=*this;
    if(next.count==4) {
      for(int i=0;i<3;i++) next.keys[i]=next.keys[i+1];
      --next.count;
    }
    next.keys[next.count++]=key;
    if(db.putBytes("devices",&next,sizeof(next))!=sizeof(next)) return false;
    *this=next;
    return true;
  }
  template<class Store> bool clear(Store &db) {
    if(db.isKey("devices") && !db.remove("devices")) return false;
    *this={};
    return true;
  }
};
}
