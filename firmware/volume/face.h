#pragma once
#include <lvgl.h>
#include <stdio.h>
#include "volume.h"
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
struct Dial {
  lv_obj_t *arc, *title, *value, *hint, *detail, *unit;
  int lastLevel = -1, lastCount = -1;
  uint32_t lastColor = 0;
  const char *lastTitle = nullptr;
  bool lastMemory = true;
  static void ticks(lv_event_t *event) {
    auto ctx = lv_event_get_draw_ctx(event);
    const int cx = lv_obj_get_width(lv_scr_act())/2 + 3;
    const int cy = lv_obj_get_height(lv_scr_act())/2;
    lv_draw_line_dsc_t line;
    lv_draw_line_dsc_init(&line);
    for (int i = 0; i <= 60; ++i) {
      const bool major = i%5 == 0;
      const int angle = 135 + (i*270+30)/60;
      auto point = [&](int r) {
        return lv_point_t{lv_coord_t(cx+r*lv_trigo_sin(angle+90)/32768),
                          lv_coord_t(cy+r*lv_trigo_sin(angle)/32768)};
      };
      const auto a = point(major ? 204 : 211), b = point(219);
      line.color = lv_color_hex(major ? 0x90A1AD : 0x374956);
      line.width = major ? 3 : 2;
      lv_draw_line(ctx,&line,&a,&b);
    }
  }
  void create() {
    auto root = lv_scr_act();
    lv_obj_clear_flag(root, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(root,lv_color_hex(ink),0);
    lv_obj_add_event_cb(root,ticks,LV_EVENT_DRAW_MAIN_END,nullptr);
    arc = lv_arc_create(root);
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
    title = label(&lv_font_montserrat_22,mint,-109,4);
    value = label(large(),paper,-26,-2);
    unit = label(&lv_font_montserrat_22,silver,32,1);
    lv_label_set_text(unit,"dB");
    hint = label(&lv_font_montserrat_18,silver,91,1);
    detail = label(&lv_font_montserrat_18,silver,158,2);
  }
  void show(const State &s) {
    const char *text = status(s);
    const uint32_t accent = s.phase == Phase::Fault ? coral :
        s.phase == Phase::Waiting ? silver : s.muted ? amber : mint;
    if (lastLevel == s.level && lastTitle == text && lastCount == int(s.syncCount) &&
        lastMemory == s.memoryOK) return;
    if (accent != lastColor) {
      lv_obj_set_style_arc_color(arc,lv_color_hex(accent),LV_PART_INDICATOR);
      lv_obj_set_style_text_color(title,lv_color_hex(accent),0);
      lastColor = accent;
    }
    if (lastLevel != s.level) {
      char buf[12];
      snprintf(buf,sizeof(buf),"%s%u.%u",s.level ? "-" : "",unsigned(s.level/2),unsigned(s.level%2)*5);
      lv_label_set_text(value,buf);
      lv_arc_set_value(arc,255-s.level);
      lastLevel = s.level;
    }
    if (lastTitle != text) lv_label_set_text(title,text);
    const char *action = s.phase == Phase::Fault ? "POWER OFF V2" :
      s.phase == Phase::Waiting ? "CHECK V2 POWER" :
      s.phase == Phase::Sync ? "INITIALIZING" :
      s.muted ? "PRESS TO UNMUTE" : "PRESS TO MUTE";
    if (lastTitle != text) lv_label_set_text(hint,action);
    if (s.phase == Phase::Sync) lv_label_set_text_fmt(detail,"%u / 16",s.syncCount);
    else if (s.phase == Phase::Fault) lv_label_set_text_fmt(detail,"ERR %u",unsigned(s.error));
    else if (!s.memoryOK) lv_label_set_text(detail,"NVS ERR");
    else lv_label_set_text_fmt(detail,"CODE %03u",unsigned(s.level));
    lastTitle = text;
    lastCount = int(s.syncCount);
    lastMemory = s.memoryOK;
  }
};
}
