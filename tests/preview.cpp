// Render the actual LVGL widgets on a host display. Run in a temporary directory.
#include "face.h"
#include <cassert>
#include <cstring>
static lv_color_t frame[466][472], buf[472*20];
static void flush(lv_disp_drv_t *d, const lv_area_t *a, lv_color_t *p) {
  for (int y=a->y1;y<=a->y2;y++)
    for (int x=a->x1;x<=a->x2;x++) frame[y][x] = *p++;
  lv_disp_flush_ready(d);
}
int main() {
  lv_init();
  lv_disp_draw_buf_t db;
  lv_disp_draw_buf_init(&db,buf,nullptr,472*20);
  lv_disp_drv_t d;
  lv_disp_drv_init(&d);
  d.hor_res=472; d.ver_res=466; d.draw_buf=&db; d.flush_cb=flush;
  lv_disp_drv_register(&d);
  face::Dial dial;
  dial.create();
  volume::State s;
  remote::Radio radio;
  auto show = [&](const char *path) {
    dial.show(s,radio);
    lv_refr_now(nullptr);
    FILE *f=fopen(path,"wb");
    assert(f);
    fprintf(f,"P6\n466 466\n255\n");
    for (int y=0;y<466;y++) for (int x=0;x<466;x++) {
      const int r2=(x-233)*(x-233)+(y-233)*(y-233);
      unsigned c = r2<233*233 ? lv_color_to32(frame[y][x+6]) : 0;
      fputc(c>>16 & 255,f); fputc(c>>8 & 255,f); fputc(c & 255,f);
    }
    fclose(f);
  };
  show("wait.ppm");
  s.phase=volume::Phase::Sync; s.syncCount=10; show("sync.ppm");
  s.phase=volume::Phase::Ready; s.syncCount=16;
  s.ladder={{255,255},{255,255}}; show("mute.ppm");
  assert(!strcmp(face::status(s),"MUTE"));
  s.level=48; s.muted=false; s.ladder={{48,48},{255,255}};show("before.ppm");
  s.level=47;
  assert(s.busy() && !strcmp(face::status(s),"VOLUME"));
  show("turn.ppm");
  s.ladder={{47,47},{255,255}};
  assert(!s.busy() && !strcmp(face::status(s),"VOLUME"));
  show("volume.ppm");
  s.muted=true;
  assert(!strcmp(face::status(s),"MUTING"));
  s.muted=false;
  for(unsigned i=1;i<=5;++i) {
    s.cfg.theme=i;
    char name[24]; snprintf(name,sizeof(name),"theme%u.ppm",i); show(name);
  }
  s.cfg.theme=0;
  s.page=volume::Page::Settings; show("settings.ppm");
  assert(!lv_obj_has_flag(dial.focus,LV_OBJ_FLAG_HIDDEN));
  s.item=volume::Item::Blank; show("settings-blank.ppm");
  assert(!strcmp(lv_label_get_text(dial.rows[2]),"Display off"));
  s.item=volume::Item::Limit; s.page=volume::Page::Edit; show("edit.ppm");
  s.page=volume::Page::Presets;show("presets.ppm");
  radio.ready=true;strcpy(radio.ssid,"Volume-TEST23");strcpy(radio.password,"VZZZZZZZWWWWWWWW");
  s.page=volume::Page::Join;show("join.ppm");
  radio.clients=1;show("getting-ip.ppm");
  radio.leases=1;show("ip-ok.ppm");
  s.page=volume::Page::Open;show("open.ppm");
  radio.clients=radio.leases=0;
  s.lan=true; radio.station=radio.named=true; radio.rssi=-58;
  strcpy(radio.ip,"192.168.100.210");show("home-wifi.ppm");
  s.page=volume::Page::Network; s.hasProfile=true; s.choice=volume::Panel::Choice::Home;
  show("network.ppm");
  s.deviceName={"Studio 300B"}; ++s.revision; show("renamed.ppm");
  assert(strstr(lv_label_get_text(dial.rows[0]),"Studio 300B"));
  s.deviceName={"客廳"}; ++s.revision; show("unicode.ppm");
  assert(!strcmp(lv_label_get_text(dial.rows[0]),"WI-FI"));
  s.choice=volume::Panel::Choice::Revoke; s.trusted=2; show("trusted.ppm");
  s.page=volume::Page::Revoke; show("revoke.ppm");
  assert(lv_obj_has_flag(dial.focus,LV_OBJ_FLAG_HIDDEN));
  s.page=volume::Page::Approve; s.challenge=123456; show("approve.ppm");
  s.page=volume::Page::Home;
  s.level=255; s.ladder={{255,255},{255,255}};show("min.ppm");
  s.cfg.theme=1; s.phase=volume::Phase::Fault; s.error=volume::Error::Link; show("fault.ppm");
  assert(!strcmp(lv_label_get_text(dial.rows[2]),"Wait for lines low"));
  s.retry=volume::Retry::Ready; show("retry.ppm");
  assert(!strcmp(lv_label_get_text(dial.rows[2]),"Hold knob 2s"));
  s.retry=volume::Retry::Release; show("release.ppm");
  assert(!strcmp(lv_label_get_text(dial.rows[2]),"Release knob"));
  s.phase=volume::Phase::Waiting; s.error=volume::Error::None; show("recovered.ppm");
  assert(!strcmp(lv_label_get_text(dial.rows[2]),"WAIT V2"));
}
