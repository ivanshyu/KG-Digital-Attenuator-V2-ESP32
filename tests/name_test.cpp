#include "home_wifi.h"
#include <cassert>
#include <iostream>
using namespace volume;

struct Store {
  DeviceName saved;
  unsigned writes=0;
  bool fail=false;
  bool isKey(const char *key) { return !strcmp(key,"dialName") && writes; }
  size_t getBytes(const char *,DeviceName *out,size_t n) { *out=saved; return n; }
  size_t putBytes(const char *key,const DeviceName *in,size_t n) {
    assert(!strcmp(key,"dialName"));
    if(fail) return 0;
    ++writes; saved=*in; return n;
  }
};

int main() {
  Store db;
  Controller c;
  c.deviceName.load(db);
  assert(!strcmp(c.deviceName.text,"Viewe") && !c.canRename());
  c.switchNetwork(true,false);
  assert(c.canRename());
  DeviceName name;
  for(const char *bad:{"", " ", " A", "A ", "a\nb", "\x7f", "\x80", "\xc0\x80",
                       "\xe0\x80\x80","\xed\xa0\x80","\xf4\x90\x80\x80","\xf0\x90",
                       "\xe2\x80\xae", "　"}) {
    strcpy(name.text,bad);
    assert(!c.deviceName.save(db,name));
  }
  memset(name.text,'x',sizeof(name.text));
  assert(!name.valid() && !db.writes);
  name.text[32]=0;
  assert(name.valid() && name.onDial());
  assert(c.deviceName.save(db,name));
  assert(c.deviceName.save(db,name) && db.writes==1);
  c.switchNetwork(true,true);
  const auto epoch=c.radioEpoch;
  assert(c.canRename());
  name={"客廳 300B"};
  assert(!name.onDial());
  db.fail=true;
  assert(!c.deviceName.save(db,name) && c.deviceName.text[0]=='x');
  db.fail=false;
  assert(c.deviceName.save(db,name));
  Controller reboot;
  reboot.deviceName.load(db);
  assert(!strcmp(reboot.deviceName.text,name.text));
  assert(c.lan && epoch==c.radioEpoch && !c.pulses && c.muted);
  c.phase=Phase::Sync;
  assert(!c.canRename());
  c.phase=Phase::Fault;
  assert(!c.canRename());
  std::cout<<"Device name validation, idle gate and persistence OK\n";
}
