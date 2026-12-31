#pragma once
#include <lvgl.h>
#include <stdio.h>
#include "remote.h"
#include "numerals.h"

namespace face {
using volume::Phase;
using volume::State;
constexpr uint32_t ink = 0x060A0E, paper = 0xFAF8F2, amber = 0xFFB65C,
                   mint = 0x64E4C3, coral = 0xFF7567, silver = 0xA4B5C4;
inline int glyph(uint32_t c) {
  return c == '-' ? 0 : c == '.' ? 1 : c >= '0' && c <= '9' ? int(c - '0')+2 : -1;
}
inline const lv_font_t *large() {
  static lv_font_t font{};
  font.line_height = 82;
  font.base_line = 12;
  font.get_glyph_dsc = [](const lv_font_t *, lv_font_glyph_dsc_t *d, uint32_t c, uint32_t) {
    const int i = glyph(c);
    if (i < 0) return false;
    const auto &g = digits::glyphs[i];
    d->adv_w = g.advance; d->box_w = g.w; d->box_h = g.h;
    d->ofs_x = g.x; d->ofs_y = g.y; d->bpp = 8; d->is_placeholder = 0;
    return true;
  };
  font.get_glyph_bitmap = [](const lv_font_t *, uint32_t c) -> const uint8_t * {
    const int i = glyph(c);
    return i < 0 ? nullptr : digits::glyphs[i].pixels;
  };
  return &font;
}
inline const char *status(const State &s) {
  if (s.phase == Phase::Fault) return "STOP";
  if (s.phase == Phase::Waiting) return "WAIT V2";
  if (s.phase == Phase::Sync) return "SYNC";
  if (s.muted && s.busy()) return "MUTING";
  return s.muted ? "MUTE" : "VOLUME";
}
inline lv_obj_t *label(const lv_font_t *font, uint32_t color, int y, int spacing = 0) {
  auto obj = lv_label_create(lv_scr_act());
  lv_obj_set_style_text_font(obj,font,0);
  lv_obj_set_style_text_color(obj,lv_color_hex(color),0);
  lv_obj_set_style_text_letter_space(obj,spacing,0);
  lv_label_set_text(obj,"");
  lv_obj_align(obj,LV_ALIGN_CENTER,3,y);
  return obj;
}
inline void db(char *out,size_t size,unsigned code) {
  snprintf(out,size,"%s%u.%u",code?"-":"",code/2,(code%2)*5);
}
inline const char *themeName(int n) {
  constexpr const char *names[]={"Classic","Analog","Vintage","Minimal","Technical","Stealth"};
  return names[n];
}
inline const char *itemName(volume::Item item) {
  constexpr const char *names[]={"Wi-Fi remote","Max volume","Startup","Brightness","Display off",
    "Encoder","Theme","Presets","Dim 20 dB","Pure audio","Exit"};
  return names[int(item)];
}
inline unsigned indicated(const State &s) { return s.muted?s.level:s.target(); }
struct Dial {
  lv_obj_t *focus=nullptr,*arc=nullptr,*qr=nullptr,*rows[8]{};
  State shown;
  remote::Radio wifi;
  bool initialized=false;
  static void draw(lv_event_t *e) {
    const auto &s=static_cast<Dial*>(lv_event_get_user_data(e))->shown;
    if(s.dark() || !s.home() || s.phase==Phase::Fault) return;
    auto *ctx=lv_event_get_draw_ctx(e);
    lv_draw_line_dsc_t pen;
    lv_draw_line_dsc_init(&pen);
    auto line=[&](int x,int y,int u,int v,int width,uint32_t color) {
      pen.color=lv_color_hex(color); pen.width=width;
      const lv_point_t a{lv_coord_t(239+x),lv_coord_t(233+y)},b{lv_coord_t(239+u),lv_coord_t(233+v)};
      lv_draw_line(ctx,&pen,&a,&b);
    };
    auto ray=[&](int angle,int from,int to,int w,uint32_t color,int y=0) {
      int u=lv_trigo_sin(angle+90), v=lv_trigo_sin(angle);
      line(from*u/32768,y+from*v/32768,to*u/32768,y+to*v/32768,w,color);
    };
    int theme=s.cfg.theme;
    if(theme==0 || theme==2) {
      for(int i=0;i<=60;i++) {
        const bool major=i%5==0;
        ray(135+(i*270+30)/60,major?204:211,219,major?3:2,
          theme==2?(major?0xFFC575:0x795030):(major?0x90A1AD:0x374956));
      }
    } else if(theme==1) {
      for(int i=0;i<=48;i++) {
        bool major=i%6==0;
        ray(210+i*120/48,major?147:157,166,major?3:2,
            i>41?0xFF7963:major?0xCFDED8:0x456262,-9);
      }
      ray(210+(255-indicated(s))*120/255,-5,144,4,s.muted?amber:mint,-9);
      line(-6,-9,6,-9,10,paper);
    } else if(theme==4) {
      for(int bank=0;bank<2;++bank) for(int bit=0;bit<8;++bit) {
        const int mask=128>>bit;
        uint32_t c=!(s.ladder.known[bank]&mask)?0x3B4251:
                   (s.ladder.code[bank]&mask)?0x6AE6FA:0x1B4456;
        line(-78+bit*24,84+bank*32,-60+bit*24,84+bank*32,16,c);
      }
    }
  }
  void create() {
    auto root=lv_scr_act();
    lv_obj_clear_flag(root,LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(root,draw,LV_EVENT_DRAW_MAIN_END,this);
    arc=lv_arc_create(root);
    lv_obj_remove_style_all(arc);
    lv_obj_clear_flag(arc,LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(arc,384,384);
    lv_obj_align(arc,LV_ALIGN_CENTER,3,0);
    lv_arc_set_rotation(arc,135);
    lv_arc_set_bg_angles(arc,0,270);
    lv_arc_set_range(arc,0,255);
    lv_obj_set_style_arc_width(arc,7,LV_PART_MAIN);
    lv_obj_set_style_arc_width(arc,7,LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(arc,true,LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(arc,lv_color_hex(0x1E2A35),LV_PART_MAIN);
    // One reusable focus ring behind the labels. It never receives input.
    focus=lv_obj_create(root);
    lv_obj_remove_style_all(focus);
    lv_obj_clear_flag(focus,LV_OBJ_FLAG_CLICKABLE|LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_radius(focus,20,0);
    lv_obj_set_style_border_width(focus,3,0);
    lv_obj_set_style_border_color(focus,lv_color_hex(mint),0);
    lv_obj_set_style_bg_color(focus,lv_color_hex(0x0E292C),0);
    lv_obj_set_style_bg_opa(focus,LV_OPA_COVER,0);
    for(auto &r:rows) r=label(&lv_font_montserrat_18,silver,0);
  }
  void row(int i,const char *t,int y,uint32_t c=silver,int size=18,int spacing=0,int x=0) {
    auto r=rows[i];
    auto font=size==84?large():size==48?&lv_font_montserrat_48:
              size==28?&lv_font_montserrat_28:size==22?&lv_font_montserrat_22:&lv_font_montserrat_18;
    if(lv_obj_get_style_text_font(r,0)!=font) lv_obj_set_style_text_font(r,font,0);
    if(lv_obj_get_style_text_color(r,0).full!=lv_color_hex(c).full)
      lv_obj_set_style_text_color(r,lv_color_hex(c),0);
    if(lv_obj_get_style_text_letter_space(r,0)!=spacing) lv_obj_set_style_text_letter_space(r,spacing,0);
    if(strcmp(lv_label_get_text(r),t)) lv_label_set_text(r,t);
    lv_obj_align(r,LV_ALIGN_CENTER,3+x,y);
    lv_obj_clear_flag(r,LV_OBJ_FLAG_HIDDEN);
    used|=1<<i;
  }
  unsigned used=0;
  void menu(const State &s) {
    using namespace volume;
    char val[42]{},buf[24]{};
    if(s.page==Page::Approve) {
      row(0,s.remembering?"TRUST DEVICE":"PAIR PHONE", -130,mint,22,3);
      row(1,"Match this number",-70);
      snprintf(val,sizeof(val),"%06lu",(unsigned long)s.challenge);
      row(2,val,-6,paper,48,4);
      row(3,"Press knob to allow",72,mint,22);
      row(4,s.remembering && s.trusted>=4?"Full: replaces oldest":"Tap to cancel",130);
      return;
    }
    if(s.page==Page::Network) {
      constexpr const char *choices[]={"Direct","Home Wi-Fi","Off","Forget Wi-Fi","Forget devices"};
      constexpr const char *hints[]={"Pair or set up Wi-Fi","Reconnect at startup","Disable auto-connect","Remove saved network",""};
      constexpr int n=int(Panel::Choice::Count);
      static_assert(sizeof(choices)/sizeof(*choices)==n);
      snprintf(buf,sizeof(buf),"%u trusted  /  4",unsigned(s.trusted));
      int i=int(s.choice);
      // This build's Montserrat font covers basic Latin only.
      if(s.deviceName.onDial()) {
        const char *name=s.deviceName.text;
        snprintf(val,sizeof(val),strlen(name)>14?"WI-FI / %.11s...":"WI-FI / %s",name);
        row(0,val,-155,mint,18);
      } else row(0,"WI-FI",-155,mint,18,3);
      row(1,choices[(i+n-1)%n],-95,silver,22);
      row(2,choices[i],-18,paper,28);
      row(3,s.trustError?"Trust storage error":s.storageError?"Storage error":
        s.choice==Panel::Choice::Revoke?buf:i%2 && !s.hasProfile?"Set up via Direct first":hints[i],20,mint,18);
      row(4,choices[(i+1)%n],88,silver,22);
      row(5,"BACK",162,silver,18,2);
      return;
    }
    if(s.page==Page::Revoke) {
      row(0,"Forget all devices?",-86,paper,28);
      row(1,"Home Wi-Fi stays saved",-38);
      row(2,"Hold knob to erase",22,coral,22);
      row(3,"Tap to cancel",98);
      return;
    }
    if(s.page==Page::Forget) {
      row(0,"Forget Wi-Fi?",-83,paper,28);
      row(1,"Hold knob to erase",2,coral,22);
      row(2,"Tap to cancel",87);
      return;
    }
    if(s.pairing()) {
      const bool join=s.page==Page::Join && !s.lan;
      row(0,s.lan?"HOME WI-FI":join?"1 / JOIN WI-FI":"2 / OPEN REMOTE",-164,mint,18,2);
      if(!wifi.ready || wifi.station!=s.lan) {
        row(1,wifi.failed?(s.lan?"Retrying Wi-Fi":"Wi-Fi unavailable"):"Starting Wi-Fi",0,paper,28);
        row(2,s.lan?"Use Direct to set up":"Swipe right to close",100);
        return;
      }
      char url[52]; snprintf(url,sizeof(url),"http://%s/",wifi.ip);
      char payload[112];
      snprintf(payload,sizeof(payload),"WIFI:T:WPA;S:%s;P:%s;;",wifi.ssid,wifi.password);
      const char *data=join?payload:url;
      qr=lv_qrcode_create(lv_scr_act(),208,lv_color_black(),lv_color_white());
      lv_obj_set_style_border_color(qr,lv_color_white(),0);
      lv_obj_set_style_border_width(qr,24,0);
      lv_obj_set_style_border_side(qr,LV_BORDER_SIDE_FULL,0);
      lv_obj_set_size(qr,256,256);
      lv_obj_align(qr,LV_ALIGN_CENTER,3,-16);
      lv_qrcode_update(qr,data,strlen(data));
      snprintf(val,sizeof(val),"%s   %d dBm",wifi.ip,wifi.rssi);
      row(2,s.lan?val:join?wifi.ssid:wifi.ip,131,paper,18,1);
      row(3,s.lan && wifi.named?"volume.local":join?wifi.password:"Tap Pair on phone",155,silver,18);
      const char *progress=wifi.leases?"IP OK / Tap":wifi.clients?"Getting IP":"Join Wi-Fi";
      row(4,join?progress:"Tap to close",187,mint);
      return;
    }
    if(s.page==Page::Presets) {
      row(0,"PRESETS",-155,mint,18,3);
      for(int i=-1;i<=1;i++) {
        int n=(s.slot+3+i)%3;
        db(buf,sizeof(buf),s.cfg.clamp(s.cfg.preset[n]));
        snprintf(val,sizeof(val),"P%d    %s dB",n+1,buf);
        row(i+2,val,i*76,i?silver:paper,i?22:28);
      }
      row(4,"Tap to load  /  Hold to save",124,mint);
      row(5,"BACK",166,silver,18,2);
      return;
    }
    const int count=int(Item::Count);
    const int i=int(s.item);
    const bool edit=s.page==Page::Edit;
    if(edit) {
      row(0,"EDIT",-165,mint,18,3);
      row(1,itemName(s.item),-96,paper,28);
      row(2,"-",0,mint,48,0,-154);
      row(3,"+",0,mint,48,0,154);
    } else {
      snprintf(buf,sizeof(buf),"SETTINGS   %02d / %02d",i+1,count);
      row(0,buf,-162,mint,18,1);
      row(1,itemName(Item((i+count-1)%count)),-88,silver,22);
      row(2,itemName(s.item),-20,paper,28);
      row(3,itemName(Item((i+1)%count)),88,silver,22);
    }
    constexpr const char *times[]={"Always on","15 sec","1 min","3 min","5 min"};
    constexpr const char *speeds[]={"Fine","Auto","Fast"};
    switch(s.item) {
      case Item::Remote: strcpy(val,s.storageError?"Storage error":s.lan?"Home Wi-Fi":s.remote?"Direct":"Off"); break;
      case Item::Limit: case Item::Startup:
        if(s.item==Item::Startup && !s.cfg.startup) strcpy(val,"Last saved");
        else {
          db(buf,sizeof(buf),s.item==Item::Startup?s.cfg.startup:s.cfg.limit);
          snprintf(val,sizeof(val),"%s dB",buf);
        }
        break;
      case Item::Brightness: snprintf(val,sizeof(val),"%u%%",unsigned(s.cfg.brightness)*10); break;
      case Item::Blank: strcpy(val,times[s.cfg.blank]); break;
      case Item::Speed: strcpy(val,speeds[s.cfg.speed]); break;
      case Item::Style: strcpy(val,themeName(s.cfg.theme)); break;
      case Item::Memories: strcpy(val,"Load or save"); break;
      case Item::Attenuate: strcpy(val,s.dim?"Restore":"Enable"); break;
      case Item::Pure: strcpy(val,"Hold knob to exit"); break;
      default: strcpy(val,"Return to dial");
    }
    row(4,val,edit?0:22,mint,edit?28:22);
    if(edit) row(5,"Turn to adjust",87);
    row(6,edit?"DONE":"BACK",161,mint,18,2);
  }
  void show(const State &s,const remote::Radio &radio={}) {
    bool changed=!initialized || shown.retry!=s.retry || shown.error!=s.error || shown.phase!=s.phase || shown.page!=s.page ||
      shown.item!=s.item || shown.choice!=s.choice || shown.slot!=s.slot ||
      shown.trustError!=s.trustError || shown.trusted!=s.trusted ||
      shown.revision!=s.revision || shown.level!=s.level || shown.muted!=s.muted ||
      shown.syncCount!=s.syncCount || shown.memoryOK!=s.memoryOK || shown.dark()!=s.dark() ||
      shown.cfg.theme!=s.cfg.theme || (s.muted && shown.busy()!=s.busy()) ||
      (s.cfg.theme==4 && shown.pulses!=s.pulses) ||
      wifi.ready!=radio.ready || wifi.failed!=radio.failed ||
      (s.pairing() && (wifi.rssi!=radio.rssi || strcmp(wifi.ip,radio.ip) ||
                       wifi.clients!=radio.clients || wifi.leases!=radio.leases ||
                       strcmp(wifi.password,radio.password) ||
                       wifi.station!=radio.station || wifi.named!=radio.named || strcmp(wifi.ssid,radio.ssid)));
    if(!changed) return;
    const bool redraw=!initialized || shown.phase!=s.phase || shown.page!=s.page || shown.dark()!=s.dark() ||
        shown.cfg.theme!=s.cfg.theme || s.cfg.theme==1 || s.cfg.theme==4;
    shown=s; wifi=radio; initialized=true;
    if(qr) { lv_obj_del(qr); qr=nullptr; }
    const int theme=s.cfg.theme;
    bool dark=s.dark() && s.phase!=Phase::Fault;
    bool dial=s.home() || s.phase==Phase::Fault;
    bool ring=dial && s.phase!=Phase::Fault && !dark && (theme==0 || theme==2);
    if(redraw) {
      lv_obj_set_style_bg_color(lv_scr_act(),lv_color_hex(dark||theme==3||theme==5?0:
        theme==2?0x1B100B:ink),0);
      lv_obj_invalidate(lv_scr_act());
    }
    const bool list=s.page==volume::Page::Settings || s.page==volume::Page::Network;
    const bool edit=s.page==volume::Page::Edit;
    if(!dark && !dial && (list || edit || s.page==volume::Page::Presets)) {
      lv_obj_set_size(focus,edit?380:342,list?92:70);
      lv_obj_align(focus,LV_ALIGN_CENTER,3,0);
      lv_obj_clear_flag(focus,LV_OBJ_FLAG_HIDDEN);
    } else lv_obj_add_flag(focus,LV_OBJ_FLAG_HIDDEN);
    if(ring) lv_obj_clear_flag(arc,LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(arc,LV_OBJ_FLAG_HIDDEN);
    used=0;
    if(!dark) {
      if(dial) volumeScreen(s,theme);
      else menu(s);
    }
    for(unsigned i=0;i<8;i++) if(!(used&(1<<i))) lv_obj_add_flag(rows[i],LV_OBJ_FLAG_HIDDEN);
  }
  void volumeScreen(const State &s,int theme) {
    if(s.phase==Phase::Fault) {
      char reason[24];
      snprintf(reason,sizeof(reason),"STOP   /   ERR %u",unsigned(s.error));
      row(0,reason,-122,coral,22,2);
      row(1,"Power off V2",-49,paper,32);
      if(s.error==volume::Error::Link) {
        const char *hint=s.retry==volume::Retry::Release?"Release knob":
          s.retry==volume::Retry::Holding?"Keep holding...":
          s.retry==volume::Retry::Ready?"Hold knob 2s":"Wait for lines low";
        row(2,hint,24,mint,28);
        row(3,"Check control wiring",110,silver,18);
      } else row(2,"Check hardware",38,silver,22);
      return;
    }
    const bool analog=theme==1, vintage=theme==2, minimal=theme==3||theme==5;
    const bool normal=s.phase==Phase::Ready;
    const uint32_t accent=s.phase==Phase::Waiting?silver:
      s.muted?amber:vintage?0xF7AC54:theme==4?0x6AE6FA:mint;
    const unsigned code=indicated(s);
    char buf[44];
    if(lv_obj_get_style_arc_color(arc,LV_PART_INDICATOR).full!=lv_color_hex(accent).full)
      lv_obj_set_style_arc_color(arc,lv_color_hex(accent),LV_PART_INDICATOR);
    lv_arc_set_value(arc,255-code);
    db(buf,sizeof(buf),code);
    row(0,buf,analog?70:-26,vintage?0xFFCD82:paper,84,-2);
    row(1,"dB",analog?125:32,vintage?amber:silver,22,1);
    if(!minimal || !normal || s.muted || s.dim)
      row(2,normal && s.dim && !s.muted?"DIM":status(s),analog?-201:-109,accent,22,3);
    if(analog) {
      row(3,"-127",-70,silver,18,0,-162);
      row(4,"0",-70,silver,18,0,154);
    }
    if(!normal || !s.memoryOK) {
      if(!s.memoryOK) strcpy(buf,"NVS ERROR");
      else if(s.phase==Phase::Sync) snprintf(buf,sizeof(buf),"SYNC   %u / 16",s.syncCount);
      else strcpy(buf,"CHECK V2 POWER");
      row(5,buf,analog?165:96,silver);
    } else if(theme==4) {
      row(3,"1/2",84,silver,18,0,-126); row(4,"3/4",116,silver,18,0,-126);
    } else if(!analog && !minimal) {
      row(5,s.muted?(s.dim?"DIM ON   /   PRESS TO UNMUTE":"PRESS TO UNMUTE"):
                 s.dim?"-20 dB   /   SWIPE TO RESTORE":"PRESS TO MUTE",91,vintage?amber:silver,18,1);
    }
    if((!minimal && !analog) || (!normal && !analog)) {
      snprintf(buf,sizeof(buf),"%sCODE %03u",s.remote?"WI-FI   /   ":"",code);
      row(6,buf,158,silver,18,2);
    }
  }
};
}
