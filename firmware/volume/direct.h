#pragma once
#include <stdint.h>
#include <string.h>

namespace remote {
// Only the first Wi-Fi boot creates this record. Keep the two random
// fields independent, even when the network name is visible to everyone.
struct DirectKey {
  char ssid[14]{}, password[17]{};

  template<class Store, class Fill>
  bool load(Store &db,Fill fill) {
    *this={};
    uint8_t bytes[21]{};
    if(db.isKey("direct")) {
      if(db.getBytes("direct",bytes,sizeof(bytes))!=sizeof(bytes)) return false;
    } else {
      fill(bytes,sizeof(bytes));
      if(db.putBytes("direct",bytes,sizeof(bytes))!=sizeof(bytes)) return false;
    }
    // QR-friendly alphabet, no 0/O or 1/I. Prefix avoids all-hex passwords.
    constexpr char alphabet[]="ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    static_assert(sizeof(alphabet)==33,"five bits per symbol");
    memcpy(ssid,"Volume-",7);
    for(int i=0;i<6;++i) ssid[7+i]=alphabet[bytes[i]&31];
    password[0]='V';
    for(int i=0;i<15;++i) password[1+i]=alphabet[bytes[6+i]&31];
    return true;
  }
};
}
