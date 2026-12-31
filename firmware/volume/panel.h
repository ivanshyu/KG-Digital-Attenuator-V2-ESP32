#pragma once
#include <stdint.h>
#include <string.h>

namespace volume {
enum class Page : uint8_t { Home, Settings, Edit, Presets, Join, Open, Approve, Network, Forget, Revoke };
enum class Item : uint8_t { Remote, Limit, Startup, Brightness, Blank, Speed, Style,
                            Memories, Attenuate, Pure, Exit, Count };
enum class Gesture : uint8_t { None, Tap, Double, Hold, Left, Right, Up, Down };
struct Touch {
  Gesture gesture = Gesture::None;
  int x = 0, y = 0; // Relative to screen center.
};

// Recognize a gesture exactly once, on release. Debounce small touch gaps.
struct Tracker {
  bool tracking = false, previous = false;
  uint32_t start = 0, seen = 0, tapped = 0;
  int x = 0, y = 0, dx = 0, dy = 0;
  Touch sample(bool down, int px, int py, uint32_t now) {
    if (down) {
      if (!tracking) { tracking=true; x=px; y=py; start=now; }
      seen=now; dx=px-x; dy=py-y;
      return {};
    }
    if (!tracking || now-seen<45) return {};
    tracking=false;
    const int ax=dx<0?-dx:dx, ay=dy<0?-dy:dy;
    Gesture g;
    if (ax>55 || ay>55) g=ax>ay ? (dx>0?Gesture::Right:Gesture::Left)
                                  : (dy>0?Gesture::Down:Gesture::Up);
    else if (ax>25 || ay>25) g=Gesture::None;
    else if (seen-start>=800) g=Gesture::Hold;
    else if (previous && now-tapped<340) g=Gesture::Double;
    else g=Gesture::Tap;
    previous=g==Gesture::Tap;
    tapped=now;
    return {g,x,y};
  }
};

struct Settings {
  uint8_t version=1, limit=0, startup=0, brightness=6, blank=2, speed=1, theme=0;
  uint8_t preset[3]={120,90,60};
  bool valid() const {
    return version==1 && limit<=254 && (!startup || startup>=80) &&
           brightness>=1 && brightness<=10 && blank<5 && speed<3 && theme<6;
  }
  uint8_t clamp(int code) const { return code<limit ? limit : code>255 ? 255 : uint8_t(code); }
  uint32_t timeout() const {
    constexpr uint32_t ms[]={0,15000,60000,180000,300000};
    return ms[blank];
  }
};
static_assert(sizeof(Settings)==10,"Settings layout changed");

struct Panel {
  Settings cfg;
  // Runtime only. Never include a router password in display or status snapshots.
  enum class Choice : uint8_t { Direct, Home, Off, Forget, Revoke, Count };
  bool eraseTrust=false, trustError=false, remembering=false;
  uint8_t trusted=0;
  Choice choice=Choice::Direct;
  bool lan=false, hasProfile=false, eraseProfile=false, autoHome=false, storageError=false;
  uint32_t radioEpoch=0;
  Page page=Page::Home;
  Item item=Item::Remote;
  uint8_t slot=0;
  bool dim=false, pure=false, asleep=false, remote=false;
  uint32_t revision=1;
  uint32_t challenge=0;
  bool pairing() const { return page==Page::Join || page==Page::Open; }
  bool home() const { return page==Page::Home; }
  bool dark() const { return pure || asleep; }
};

enum class Op : uint8_t { None, Set, Mute, Unmute, Dim, Restore, Recall, Theme };
struct Command {
  Op op=Op::None;
  int value=0;
  uint32_t revision=0;
};
}
