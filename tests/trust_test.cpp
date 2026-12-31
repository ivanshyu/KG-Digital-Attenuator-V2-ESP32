#include "trust.h"
#include <cassert>
#include <string>
using namespace remote;
using namespace volume;
struct Store {
  std::string data;
  int writes=0;
  bool fail=false;
  bool isKey(const char *name){assert(!strcmp(name,"devices"));return !data.empty();}
  bool remove(const char *){if(fail)return false;data.clear();return true;}
  size_t getBytes(const char *,void *p,size_t n){
    if(n!=data.size())return 0;
    memcpy(p,data.data(),n);
    return n;
  }
  size_t putBytes(const char *,const void *p,size_t n){
    if(fail)return 0;
    writes++;
    data.assign(static_cast<const char*>(p),n);
    return n;
  }
};
int main(){
  Store db;
  TrustList list;
  PublicKey pub{};
  assert(list.load(db) && !list.count && !list.add(db,pub));
  pub.data[0]=4;
  for(int n=1;n<=5;n++){
    pub.data[1]=n;
    assert(list.add(db,pub) && list.add(db,pub));
    assert(db.writes==n);
  }
  TrustList boot;
  assert(boot.load(db) && boot.count==4 && boot.keys[0].data[1]==2);
  db.fail=true;pub.data[1]=6;
  assert(!boot.add(db,pub) && boot.keys[3].data[1]==5);
  assert(!boot.clear(db) && boot.count==4);
  db.fail=false;
  db.data[0]=9;
  assert(!boot.load(db) && boot.count==0);
  assert(list.clear(db) && boot.load(db) && !boot.count);
  Controller c;
  c.switchNetwork(true,true);
  c.hasProfile=true;
  auto select=[&]{
    c.page=Page::Network;
    c.choice=Panel::Choice::Forget;
    c.interact(1,1,{},false,false);
    assert(c.choice==Panel::Choice::Revoke);
    c.choose(2);assert(c.page==Page::Revoke);
  };
  select();
  c.interact(3,0,{Gesture::Tap},false,false);
  assert(!c.eraseTrust);
  select();const auto epoch=c.radioEpoch;
  c.interact(4,0,{},false,true);
  assert(c.eraseTrust && c.autoHome && c.hasProfile && c.radioEpoch!=epoch);
  puts("Trusted device storage, reboot, capacity, write failure, physical revoke and Home preservation OK");
}
