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
  auto show = [&](const char *path) {
    dial.show(s);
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
  s.level=255; s.ladder={{255,255},{255,255}};show("min.ppm");
  s.phase=volume::Phase::Fault; show("fault.ppm");
}
