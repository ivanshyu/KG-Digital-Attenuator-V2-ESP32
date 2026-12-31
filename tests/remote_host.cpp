// Stdio bridge for a browser smoke test. Use the real controller, without GPIO.
#include "remote.h"
#include <iostream>
#include <string>
using namespace volume;
int main() {
  Controller c;
  c.start(100);
  c.phase=Phase::Ready;
  c.ladder={{255,255},{255,255}};
  c.interact(0,0,{Gesture::Hold},false,false);
  remote::Session session;
  std::string line;
  uint32_t now=0;
  while(std::getline(std::cin,line)) {
    ++now;
    if(line=="approve") c.interact(now,0,{},true,false);
    if(line=="turn") c.interact(now,-1,{},false,false);
    session.check(c,c.approved);
    const auto sep=line.find('|');
    const std::string key=line.substr(0,sep);
    const std::string body=line.substr(sep+1);
    if(!session.paired) {
      if(body=="pair" && session.start(key.c_str(),123456)) c.request(session.challenge,now);
      std::cout<<(session.challenge?"{\"pair\":\"pending\",\"number\":123456}":"{\"pair\":\"request\"}")<<std::endl;
      continue;
    }
    if(sep!=std::string::npos && body!="status") {
      Command cmd;
      if(!session.matches(key.c_str()) || !remote::parse(body.c_str(),cmd) || !c.apply(cmd,now)) {
        std::cout<<"{\"conflict\":true}"<<std::endl;
        continue;
      }
    }
    c.ladder.code[0]=c.ladder.code[1]=c.target();
    char json[256];
    remote::status(json,sizeof(json),c);
    std::cout<<json<<std::endl;
  }
}
