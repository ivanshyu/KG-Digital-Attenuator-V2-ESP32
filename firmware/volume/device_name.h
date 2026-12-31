#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace volume {
// Display label only. Never used for addressing, authentication or Wi-Fi.
struct DeviceName {
  char text[33]="Viewe";

  bool valid() const {
    const size_t n=strnlen(text,sizeof(text));
    if(!n || n==sizeof(text) || text[0]==' ' || text[n-1]==' ') return false;
    // Decode scalar values so a malformed or truncated label never reaches a client.
    bool visible=false;
    for(size_t i=0;i<n;) {
      uint32_t cp=uint8_t(text[i++]);
      if(cp>=128) {
        if(cp<0xc2 || cp>0xf4) return false;
        const unsigned extra=cp<0xe0?1:cp<0xf0?2:3;
        if(i+extra>n) return false;
        cp&=0x7f>>(extra+1);
        for(unsigned j=0;j<extra;j++) {
          uint8_t b=text[i++];
          if((b&0xc0)!=0x80) return false;
          cp=cp*64+(b&63);
        }
        if((extra==2 && cp<0x800) || (extra==3 && cp<0x10000) ||
           (cp>=0xd800 && cp<=0xdfff) || cp>0x10ffff) return false;
      }
      if(cp<32 || (cp>=127 && cp<=159) || (cp>=0x2028 && cp<=0x202e) ||
         (cp>=0x2066 && cp<=0x2069)) return false;
      if(cp>32 && cp!=0xa0 && cp!=0x3000 && cp!=0xfeff &&
         !(cp>=0x2000 && cp<=0x200f)) visible=true;
    }
    return visible;
  }
  bool onDial() const {
    for(const char *p=text;*p;p++) if(uint8_t(*p)>126) return false;
    return true;
  }
  template<class Store> void load(Store &db) {
    DeviceName saved;
    if(db.isKey("dialName") && db.getBytes("dialName",&saved,sizeof(saved))==sizeof(saved)
       && saved.valid()) *this=saved;
  }
  template<class Store> bool save(Store &db,const DeviceName &next) {
    if(!next.valid()) return false;
    if(!strcmp(text,next.text)) return true;
    if(db.putBytes("dialName",&next,sizeof(next))!=sizeof(next)) return false;
    *this=next;
    return true;
  }
};
}
