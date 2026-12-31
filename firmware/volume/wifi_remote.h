#pragma once
#include <WiFi.h>
#include <atomic>
#include <bootloader_random.h>
#include <esp_wifi.h>
#include <esp_netif.h>
#include "direct.h"
#include "proof.h"
#include <Preferences.h>
#include "home_wifi.h"
#include <ESPmDNS.h>
#include <esp_random.h>
#include <esp_http_server.h>
#include "remote.h"
#include "web_page.h"

namespace remote {
struct Reply {uint32_t id; bool applied;};
struct Channel {
  State state;
  Radio radio;
  uint32_t approved=0;
};
inline Channel snapshot();
inline void updateRadio(const Radio &radio);

// HTTP never touches the GPIO bus, NVS or LVGL. Only one HTTP handler runs
// at a time. The controller consumes requests between complete relay pulses.
struct Server {
  httpd_handle_t handle=nullptr;
  QueueHandle_t commands=nullptr, replies=nullptr;
  Session session, replacement;
  Radio radio;
  uint32_t seq=0;
  bool begin() {
    commands=xQueueCreate(1,sizeof(Packet));
    replies=xQueueCreate(1,sizeof(Reply));
    return commands && replies;
  }
  void consume(Controller &c,uint32_t now) {
    Packet p;
    if(!commands || xQueueReceive(commands,&p,0)!=pdTRUE) return;
    bool accepted=false;
    if(now-p.at<400 && c.remote && p.epoch==c.radioEpoch) {
      accepted=p.challenge ? c.request(p.challenge,now) : c.apply(p.cmd,now);
#ifndef DIAL_BLE
      if(accepted && p.challenge) {
        enrollment=p;
        c.remembering=p.device.present();
      }
#endif
    }
    // Publish before acknowledging so the response carries the new state.
    pending={p.id,accepted};
  }
  Reply pending{};
  void acknowledge() {
    if(pending.id) { xQueueOverwrite(replies,&pending); pending={}; }
  }
  bool dispatch(Command cmd,uint32_t code=0,PublicKey device={}) {
    if(++seq==0) ++seq;
    const Packet p{cmd,code,millis(),seq,
#ifdef DIAL_BLE
                   snapshot().state.radioEpoch
#else
                   epoch
#endif
    ,device};
    if(xQueueSend(commands,&p,0)!=pdTRUE) return false;
    Reply ack{};
    return xQueueReceive(replies,&ack,pdMS_TO_TICKS(500))==pdTRUE && ack.id==seq && ack.applied;
  }
  // End shared queue
  bool running=false, mdns=false, station=false, scanning=false;
  uint32_t epoch=0, lastTry=0, checked=0;
  Profiles profiles;
  DirectKey direct;
  TrustList devices;
  Packet enrollment{};
  QueueHandle_t publicKeys=nullptr;
  char nonce[33]{};
  void renewNonce() {
    uint8_t bytes[16];
    esp_fill_random(bytes,sizeof(bytes));
    for(int i=0;i<16;i++) snprintf(nonce+2*i,3,"%02x",unsigned(bytes[i]));
  }
  bool resume(const char *body,const char *key) {
    // resume <first 16 bytes of X> <64-byte signature>
    if(strlen(body)!=168 || body[39]!=' ' || !nonce[0]) return false;
    uint8_t id[16],sig[64];
    TrustList list;
    if(!readHex(body+7,16,id) || !readHex(body+40,64,sig) ||
       xQueuePeek(publicKeys,&list,0)!=pdTRUE) return false;
    char message[96];
    snprintf(message,sizeof(message),"Volume-v1|%s|%s",nonce,key);
    for(unsigned i=0;i<list.count;i++) {
      if(memcmp(list.keys[i].data+1,id,sizeof(id))) continue;
      // Only the active device may reclaim its own tab without a new click.
      if(session.paired && memcmp(session.owner.data,list.keys[i].data,65)) return false;
      if(!verifyDevice(list.keys[i],message,sig)) return false;
      renewNonce();
      session.owner=list.keys[i];
      memcpy(session.client,key,33);
      session.paired=true;
      return true;
    }
    return false;
  }
  static inline std::atomic<uint16_t> lastDisconnect{0};
  static void onDisconnect(WiFiEvent_t,WiFiEventInfo_t info) {
    lastDisconnect.store(info.wifi_ap_stadisconnected.reason);
  }
  struct Setup {
    Profile profile;
    uint32_t epoch, millisAt, id;
    bool rename;
    volume::DeviceName name;
  };
  QueueHandle_t setupQueue=nullptr, activeProfile=nullptr;
  void restore(Controller &c,Preferences &db) {
    setupQueue=xQueueCreate(1,sizeof(Setup));
    activeProfile=xQueueCreate(1,sizeof(Profile));
    publicKeys=xQueueCreate(1,sizeof(TrustList));
    if(!setupQueue || !activeProfile || !publicKeys) { c.storageError=true; return; }
    c.trustError=!c.memoryOK || !devices.load(db);
    c.trusted=devices.count;
    xQueueOverwrite(publicKeys,&devices);
    // setup() only, before RF, display and other peripherals start.
    if(!c.memoryOK || !direct.load(db,[](void *dest,size_t n) {
      bootloader_random_enable();
      esp_fill_random(dest,n);
      bootloader_random_disable();
    })) c.storageError=true;
    WiFi.onEvent(onDisconnect,ARDUINO_EVENT_WIFI_AP_STADISCONNECTED);
    if(c.memoryOK) c.deviceName.load(db);
    profiles.load(c,db);
    xQueueOverwrite(activeProfile,&profiles.stored);
  }
  void persist(Controller &c,Preferences &db) {
    if(!setupQueue || !activeProfile || !publicKeys) return;
    if(c.eraseTrust) {
      enrollment={};
      if(!c.flashIdle()) return;
      c.trustError=!c.memoryOK || !devices.clear(db);
      if(c.trustError) c.switchNetwork(false,false);
      c.eraseTrust=false;
      c.trusted=devices.count;
      xQueueOverwrite(publicKeys,&devices);
      ++c.revision;
    }
    if(enrollment.challenge) {
      if(enrollment.epoch!=c.radioEpoch || (!c.challenge && c.approved!=enrollment.challenge))
        enrollment={};
      else if(c.approved==enrollment.challenge && c.flashIdle()) {
        if(enrollment.device.present()) {
          c.trustError=!c.memoryOK || !devices.add(db,enrollment.device);
          c.trusted=devices.count;
          xQueueOverwrite(publicKeys,&devices);
          ++c.revision;
        }
        enrollment={};
      }
    }
    Setup job;
    if(xQueueReceive(setupQueue,&job,0)==pdTRUE) {
      const bool fresh=job.epoch==c.radioEpoch && millis()-job.millisAt<400;
      bool ok=false;
      if(job.rename) {
        ok=fresh && c.canRename() && c.deviceName.save(db,job.name);
        if(ok) ++c.revision;
      } else if(fresh && c.canProvision() && profiles.write(c,db,job.profile)) {
        ok=true;
        xQueueOverwrite(activeProfile,&profiles.stored);
        c.switchNetwork(true,true);
        c.wake(millis());
      }
      pending={job.id,ok};
    }
    bool erase=c.eraseProfile;
    profiles.maintain(c,db);
    if(erase && !c.eraseProfile) xQueueOverwrite(activeProfile,&profiles.stored);
  }
  bool configure(const char *body,bool rename=false) {
    if(++seq==0) ++seq;
    Setup job{{},epoch,millis(),seq,rename,{}};
    if(rename) {
      if(!decode(body,strlen(body),job.name.text,sizeof(job.name.text)) || !job.name.valid()) return false;
    } else if(!parseProfile(body,job.profile)) return false;
    if(!rename && scanning) {
      if(WiFi.scanComplete()==WIFI_SCAN_RUNNING) return false;
      WiFi.scanDelete();
      scanning=false;
    }
    if(xQueueSend(setupQueue,&job,0)!=pdTRUE) return false;
    Reply ack{};
    return xQueueReceive(replies,&ack,pdMS_TO_TICKS(800))==pdTRUE && ack.id==seq && ack.applied;
  }
  static esp_err_t send(httpd_req_t *r,const char *value,const char *type="application/json") {
    httpd_resp_set_type(r,type);
    httpd_resp_set_hdr(r,"Cache-Control","no-store");
    httpd_resp_set_hdr(r,"X-Frame-Options","DENY");
    httpd_resp_set_hdr(r,"Content-Security-Policy","default-src 'self'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; frame-ancestors 'none'; base-uri 'none'");
    return httpd_resp_sendstr(r,value);
  }
  // Keep the HTTP worker responsive during a channel scan. Only the
  // authenticated Direct client may start one. Encode untrusted SSIDs as hex.
  esp_err_t networks(httpd_req_t *r) {
    int count=scanning?WiFi.scanComplete():WiFi.scanNetworks(true,false,false,120);
    scanning=count==WIFI_SCAN_RUNNING;
    if(scanning) return send(r,R"({"scanning":true})");
    if(count<0) return send(r,R"({"networks":[]})");
    String json="{\"networks\":[";
    for(int i=0;i<count && i<24;++i) {
      String name=WiFi.SSID(i);
      if(!name.length() || WiFi.encryptionType(i)==WIFI_AUTH_OPEN) continue;
      if(json.length()>13) json+=',';
      json+='"';
      const char *hex="0123456789abcdef";
      for(size_t j=0;j<name.length();++j) {
        uint8_t c=name[j];
        json+=hex[c>>4]; json+=hex[c&15];
      }
      json+='"';
    }
    WiFi.scanDelete();
    json+="]}";
    return send(r,json.c_str());
  }
  static esp_err_t serve(httpd_req_t *r) {
    auto &self=*static_cast<Server*>(r->user_ctx);
    char host[48]{};
    if(httpd_req_get_hdr_value_str(r,"Host",host,sizeof(host))!=ESP_OK ||
       !allowedHost(host,self.radio.ip,self.mdns))
      return httpd_resp_send_err(r,HTTPD_403_FORBIDDEN,"Unknown host");
    if(r->method==HTTP_GET) return send(r,webPage,"text/html; charset=utf-8");
    return self.api(r);
  }
  esp_err_t api(httpd_req_t *r) {
    char key[33]{},body[208]{};
    if((httpd_req_get_hdr_value_str(r,"X-Volume-Key",key,sizeof(key))!=ESP_OK &&
        httpd_req_get_hdr_value_str(r,"X-KG-Key",key,sizeof(key))!=ESP_OK) ||
       !validKey(key) || !r->content_len || r->content_len>=sizeof(body))
      return httpd_resp_send_err(r,HTTPD_400_BAD_REQUEST,"Bad request");
    size_t have=0;
    while(have<r->content_len) {
      int n=httpd_req_recv(r,body+have,r->content_len-have);
      if(n<=0) return ESP_FAIL;
      have+=n;
    }
    if(strlen(body)!=have) return ESP_FAIL;
    auto view=snapshot();
    const bool wasPaired=session.paired;
    session.check(view.state,view.approved);
    if(!wasPaired && session.paired) renewNonce();
    if(!view.state.remote || view.state.eraseTrust || view.state.radioEpoch!=epoch) return send(r,"{\"pair\":\"off\"}");
    // A second client may request a fresh physical confirmation. Keep
    // the original session until the knob approves the new challenge.
    replacement.check(view.state,view.approved);
    if(replacement.paired) { session=replacement; replacement.reset(); renewNonce(); }
    bool resumed=false;
    if(!session.challenge && !replacement.challenge && !strncmp(body,"resume ",7))
      resumed=resume(body,key);
    if(!session.paired || !session.matches(key)) {
      const bool other=session.paired;
      const bool canReplace=other && view.state.pairing();
      Session &candidate=other?replacement:session;
      const char *verb=other?"replace":"pair";
      const size_t n=strlen(verb);
      if(view.state.pairing() && !candidate.challenge && !strncmp(body,verb,n) &&
         (body[n]==0 || body[n]==' ')) {
        PublicKey device{};
        if(body[n] && (strlen(body+n+1)!=130 || !readHex(body+n+1,65,device.data) ||
            !device.present() || !verifyDevice(device,nullptr,nullptr)))
          return send(r,R"({"pair":"request"})");
        const uint32_t challenge=100000+esp_random()%900000;
        if(challenge!=view.approved && candidate.start(key,challenge,device) && !dispatch({},challenge,device))
          candidate.reset();
      }
      if(candidate.challenge && candidate.matches(key)) {
        char b[64];
        snprintf(b,sizeof(b),"{\"pair\":\"pending\",\"number\":%lu}",(unsigned long)candidate.challenge);
        return send(r,b);
      }
      char request[128];
      const bool offer=view.state.trusted && !session.challenge && !replacement.challenge &&
                       (!other || session.owner.present());
      snprintf(request,sizeof(request),R"({"pair":"%s","remember":1,"replace":%d,"nonce":"%s"})",
               other?"other":"request",int(canReplace),offer?nonce:"");
      return send(r,request);
    }
    if(!station && !strcmp(body,"scan") && view.state.muted && view.state.home() &&
       !view.state.busy()) return networks(r);
    if(!station && !strncmp(body,"join ",5))
      return send(r,configure(body+5)?R"({"joining":true})":R"({"joining":false})");
    if(!strncmp(body,"rename ",7)) {
      if(!configure(body+7,true)) return send(r,R"({"conflict":true})");
      view=snapshot();
    } else if(!resumed && strcmp(body,"status") && strcmp(body,"pair")) {
      Command cmd;
      if(!parse(body,cmd) || !dispatch(cmd)) return send(r,"{\"conflict\":true}");
      view=snapshot();
    }
    // Use hex on both legs for the ASCII-only native Wi-Fi bridge.
    char nameHex[65]{};
    const char *name=view.state.deviceName.text;
    for(size_t i=0;name[i];++i) snprintf(nameHex+2*i,3,"%02x",unsigned(uint8_t(name[i])));
    char result[384];
    int n=status(result,sizeof(result),view.state);
    if(n<0 || size_t(n)>=sizeof(result)) return ESP_FAIL;
    const size_t room=sizeof(result)-n+1;
    int extra=snprintf(result+n-1,room,R"(,"direct":%d,"trustError":%d,"nameHex":"%s"})",
                       int(!station),int(view.state.trustError),nameHex);
    if(extra<0 || size_t(extra)>=room) return ESP_FAIL;
    return send(r,result);
  }
  bool listen() {
    mdns=MDNS.begin("volume");
    radio.named=mdns;
    if(mdns) MDNS.addService("http","tcp",80);
    httpd_config_t config=HTTPD_DEFAULT_CONFIG();
    renewNonce();
    config.stack_size=12288;
    config.core_id=0;
    config.lru_purge_enable=true;
    config.recv_wait_timeout=2;
    config.send_wait_timeout=2;
    if(httpd_start(&handle,&config)!=ESP_OK) return false;
    httpd_uri_t route{};
    route.uri="/"; route.method=HTTP_GET; route.handler=serve; route.user_ctx=this;
    if(httpd_register_uri_handler(handle,&route)!=ESP_OK) return false;
    route.uri="/api"; route.method=HTTP_POST;
    return httpd_register_uri_handler(handle,&route)==ESP_OK;
  }
  void closeListener() {
    if(handle) { httpd_stop(handle); handle=nullptr; }
    if(mdns) { MDNS.end(); mdns=false; }
    session.reset();
    replacement.reset();
    radio.ready=radio.named=false;
  }
  void stop() {
    closeListener();
    if(scanning) { WiFi.scanDelete(); scanning=false; }
    WiFi.mode(WIFI_OFF);
    radio={};
    running=false;
  }
  void connectHome(uint32_t now) {
    lastTry=now;
    Profile p;
    if(xQueuePeek(activeProfile,&p,0)==pdTRUE && p.valid()) {
      WiFi.setAutoReconnect(false);
      WiFi.begin(p.ssid,p.password);
    } else radio.failed=true;
  }
  bool start(uint32_t now) {
    if(!commands || !replies || !setupQueue || !activeProfile || !publicKeys) return false;
    WiFi.persistent(false);
    if(station) {
      radio.station=true;
      radio.ip[0]=0;
      if(!WiFi.mode(WIFI_STA)) return false;
      connectHome(now);
      return true;
    }
    lastDisconnect.store(0);
    // Start in AP-only mode. The authenticated network scan enables STA when needed.
    // Leave room for a second address on reconnect. Session still allows one remote.
    if(!direct.ssid[0] || !WiFi.mode(WIFI_AP) ||
       !WiFi.softAP(direct.ssid,direct.password,1,0,2,false,WIFI_AUTH_WPA2_PSK,WIFI_CIPHER_TYPE_CCMP) ||
       WiFi.softAPIP()!=IPAddress(192,168,4,1)) return false;
    wifi_config_t actual{};
    if(esp_wifi_get_config(WIFI_IF_AP,&actual)!=ESP_OK ||
       actual.ap.authmode!=WIFI_AUTH_WPA2_PSK ||
       actual.ap.ssid_len!=strlen(direct.ssid) ||
       memcmp(actual.ap.ssid,direct.ssid,actual.ap.ssid_len) ||
       memcmp(actual.ap.password,direct.password,sizeof(direct.password))) return false;
    radio.verified=true;
    strlcpy(radio.ssid,direct.ssid,sizeof(radio.ssid));
    strlcpy(radio.password,direct.password,sizeof(radio.password));
    if(!listen()) return false;
    radio.ready=true;
    return true;
  }
  void checkDirect() {
    // Count only leases for currently associated stations, never stale clients.
    wifi_sta_list_t clients{};
    if(esp_wifi_ap_get_sta_list(&clients)!=ESP_OK) return;
    esp_netif_pair_mac_ip_t pairs[2]{};
    int n=clients.num>2?2:clients.num;
    for(int i=0;i<n;++i) memcpy(pairs[i].mac,clients.sta[i].mac,6);
    radio.clients=n;
    radio.leases=0;
    if(n && esp_netif_dhcps_get_clients_by_mac(WiFi.AP.netif(),n,pairs)==ESP_OK) {
      for(int i=0;i<n;++i) if(pairs[i].ip.addr) ++radio.leases;
    }
    radio.lastDisconnect=lastDisconnect.load();
    updateRadio(radio);
  }
  void poll() {
    const auto s=snapshot().state;
    const uint32_t now=millis();
    if(s.eraseTrust) { if(running) stop(); return; }
    if(epoch!=s.radioEpoch || running!=s.remote) {
      if(running) stop();
      epoch=s.radioEpoch;
      station=s.lan;
      if(s.remote) {
        if(!start(now)) { stop(); radio.failed=true; radio.station=station; }
        running=true;
      }
      updateRadio(radio);
      return;
    }
    if(!running || now-checked<(station?1000u:500u) || !activeProfile) return;
    checked=now;
    if(!station) { if(radio.ready) checkDirect(); return; }
    IPAddress ip=WiFi.localIP();
    if(!WiFi.isConnected() || ip==IPAddress(0,0,0,0)) {
      if(handle) { closeListener(); radio.ip[0]=0; }
      if(now-lastTry>=18000) {
        radio.failed=true;
        WiFi.disconnect();
        connectHome(now);
      }
    } else {
      String address=ip.toString();
      if(!radio.ready || address!=radio.ip) {
        closeListener();
        strlcpy(radio.ip,address.c_str(),sizeof(radio.ip));
        radio.ready=listen();
        if(!radio.ready) closeListener();
        radio.failed=!radio.ready;
      }
      radio.rssi=WiFi.RSSI();
    }
    updateRadio(radio);
  }
};
}
