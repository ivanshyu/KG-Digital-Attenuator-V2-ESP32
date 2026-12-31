#pragma once
#include <stdint.h>
#include "controls.h"
#include "panel.h"
#include "device_name.h"
#include "stage_test.h"

namespace volume {
// Positive half-dB attenuation. Only this board's tested mapping is supported.
constexpr uint8_t quiet = 255, bootLimit = 80, firstStart = 100;
constexpr uint32_t settleMs = 1000, offMs = 18, mergeMs = 35, saveMs = 5000;
constexpr uint8_t atBoot(unsigned saved) {
  return saved > 255 ? firstStart : saved < bootLimit ? bootLimit : uint8_t(saved);
}
enum class Phase { Waiting, Sync, Ready, Fault };
enum class Error { None, Pins, Pulse, Link, Task };
enum class Link { Low, Idle, Invalid };
enum class Retry { Blocked, Ready, Holding, Release };

// GPIO39, 40 and 44 share the ESP32-S3 upper GPIO input register.
// Decode one snapshot. A CS transition cannot split the two idle cases.
struct LinkPins {
  static constexpr int cs=44, clk=40, din=39;
  static constexpr uint32_t csBit=1u<<(cs-32), clkBit=1u<<(clk-32), dinBit=1u<<(din-32);
  static constexpr Link classify(uint32_t pins) {
    return pins & (clkBit|dinBit) ? Link::Invalid : pins & csBit ? Link::Idle : Link::Low;
  }
  static constexpr bool selected(uint32_t pins,bool high,bool value) {
    return (pins & (csBit|clkBit|dinBit)) == ((high?clkBit:0u)|(value?dinBit:0u));
  }
};

// Count consecutive same-direction intervals. A batch accumulated during a
// relay pulse counts as one speed sample so it cannot unlock a tier by itself.
struct TurnRate {
  uint32_t last = 0;
  int direction = 0;
  unsigned medium = 0, fast = 0;

  uint8_t turn(uint8_t level, int steps, uint32_t now) {
    if (!steps) return level;
    const int sign = steps > 0 ? 1 : -1;
    const uint32_t dt = now - last;
    if (sign != direction || dt > 110) medium = fast = 0;
    else {
      if (medium < 2) ++medium;
      if (dt > 60) fast = 0;
      else if (fast < 4) ++fast;
    }
    direction = sign;
    last = now;
    const int scale = fast >= 4 ? 4 : medium >= 2 ? 2 : 1;
    // An upward accelerated step stops at -10 dB. Above it use fine steps.
    const int fineZone = 20;
    if (steps >= level) return 0;
    if (steps <= int(level) - 255) return 255;
    if (steps > 0 && level - steps <= fineZone) return level - steps;
    const int next = level - steps * scale;
    if (steps > 0 && next < fineZone) return fineZone;
    return next > 255 ? 255 : uint8_t(next);
  }
};

struct Action {
  uint8_t bank, bit;
  bool insert;
  unsigned index() const {
    // RS0..3 on the top, RS4..7 on the bottom. Interleave the two stereo banks.
    return (bit < 4 ? 3 - bit : 8 + bit - 4) + 4 * bank;
  }
  relay_probe::Side side() const {
    return stage_test::direction(insert ? 255 : 0, index());
  }
};

// Maintain the last commanded bits independently for each bank. If the user
// changes direction mid-transition, re-plan from the actual emitted commands.
struct Ladder {
  uint8_t code[2]{}, known[2]{};
  bool at(uint8_t target) const {
    return known[0] == 255 && known[1] == 255 && code[0] == target && code[1] == target;
  }
  bool next(uint8_t target, Action &out) const {
    // Insert large weights first. An unknown bit is explicitly driven during sync.
    for (int bit = 7; bit >= 0; --bit) {
      for (uint8_t bank = 0; bank < 2; ++bank) {
        if ((target & ~(code[bank] & known[bank])) & (1 << bit)) {
          out = {bank, uint8_t(bit), true};
          return true;
        }
      }
    }
    // Release smaller weights first so the largest attenuation stays until last.
    for (uint8_t bit = 0; bit < 8; ++bit) {
      for (uint8_t bank = 0; bank < 2; ++bank) {
        if ((code[bank] & ~target) & (1 << bit)) {
          out = {bank, bit, false};
          return true;
        }
      }
    }
    return false;
  }
  void commit(Action a) {
    const uint8_t mask = 1u << a.bit;
    known[a.bank] |= mask;
    if (a.insert) code[a.bank] |= mask;
    else code[a.bank] &= ~mask;
  }
};

struct State : Panel {
  DeviceName deviceName;
  Phase phase = Phase::Waiting;
  Error error = Error::None;
  Retry retry = Retry::Blocked;
  Ladder ladder;
  uint8_t level = firstStart;
  bool muted = true, memoryOK = true;
  unsigned pulses = 0, syncCount = 0;
  uint32_t duration = 0;
  uint8_t target() const { return muted ? quiet : cfg.clamp(int(level)+(dim?40:0)); }
  bool busy() const { return phase == Phase::Sync || (phase == Phase::Ready && !ladder.at(target())); }
};

class Controller : public State {
 public:
  // The service task alone owns settings, local events and remote requests.
  uint32_t activeAt=0, changedAt=0, pairAt=0;
  bool dirty=false;
  void start(unsigned saved, Settings settings={}) {
    stored=saved;
    cfg=settings.valid()?settings:Settings{};
    level=cfg.clamp(atBoot(cfg.startup?cfg.startup:saved));
    muted=true;
  }
  void stop(Error e) {
    phase=Phase::Fault;
    error=e;
    retry=Retry::Blocked;
    checkingLow=false;
    muted=true;
    ladder={};
    disconnect();
  }
  void switchNetwork(bool enable,bool homeWifi) {
    ++radioEpoch;
    approved=challenge=0;
    remote=enable;
    autoHome=lan=enable && homeWifi;
    page=!enable?Page::Home:lan?Page::Open:Page::Join;
  }
  bool canProvision() const {
    return remote && !lan && muted && !busy() && !cooling && !pure && home() &&
           !button.down && !tapping && phase!=Phase::Fault;
  }
  bool canRename() const {
    return remote && !pure && !eraseTrust && memoryOK && flashIdle() &&
           phase!=Phase::Fault && !button.down && !tapping;
  }
  bool flashIdle() const { return !busy() && !cooling; }
  void disconnect() {
    ++radioEpoch; lan=false;
    page=Page::Home;
    dim=pure=asleep=remote=false;
    approved=challenge=0;
    ++revision;
  }
  void wake(uint32_t now) {
    activeAt=now;
    asleep=false;
    ++revision;
  }
  bool settingsDue(uint32_t now) const {
    return dirty && memoryOK && !busy() && !cooling && !button.down && now-changedAt>=1800;
  }
  void modified(uint32_t now) {
    changedAt=now;
    dirty=true;
    wake(now);
  }
  void setLevel(int code,uint32_t now) {
    level=cfg.clamp(code);
    merging=true;
    turnedAt=now;
    wake(now);
  }
  void setMute(bool next,uint32_t now) {
    muted=next;
    merging=false;
    rate={};
    wake(now);
  }
  void setDim(bool next,uint32_t now) {
    dim=next;
    merging=false;
    wake(now);
  }
  // Reject stale or out-of-range actions. No remote toggle, settings override,
  // synthetic encoder acceleration, or implicit unmute on reconnect.
  bool apply(Command cmd,uint32_t now) {
    if (!remote || phase!=Phase::Ready || pure) return false;
    if (cmd.op==Op::Mute) {
      // Do not let a simultaneous physical press unmute on release.
      armed=tapping=false;
      setMute(true,now);
      return true;
    }
    if (cmd.revision!=revision || !home() || button.down || tapping) return false;
    switch(cmd.op) {
      case Op::Set:
        if(cmd.value<cfg.limit || cmd.value>255) return false;
        setLevel(cmd.value,now);
        break;
      case Op::Unmute:
        if (!muted || busy()) return false;
        setMute(false,now);
        break;
      case Op::Dim: case Op::Restore: setDim(cmd.op==Op::Dim,now); break;
      case Op::Recall:
        if(cmd.value<0 || cmd.value>=3) return false;
        setLevel(cfg.preset[cmd.value],now);
        break;
      case Op::Theme:
        if(cmd.value<0 || cmd.value>=6) return false;
        cfg.theme=uint8_t(cmd.value);
        modified(now);
        break;
      default: return false;
    }
    return true;
  }
  void adjust(int n,uint32_t now) {
    auto bound=[](int v,int low,int high){ return v<low?low:v>high?high:v; };
    switch(item) {
      case Item::Limit:
        cfg.limit=bound(int(cfg.limit)-n,0,254);
        if(level<cfg.limit) setLevel(cfg.limit,now);
        break;
      case Item::Startup:
        // Position zero means last saved, followed by -127.5 through -40.
        { int i=bound((cfg.startup?256-cfg.startup:0)+n,0,176);
          cfg.startup=i?256-i:0; }
        break;
      case Item::Brightness: cfg.brightness=bound(cfg.brightness+n,1,10); break;
      case Item::Blank: cfg.blank=bound(cfg.blank+n,0,4); break;
      case Item::Speed: cfg.speed=bound(cfg.speed+n,0,2); break;
      case Item::Style: cfg.theme=bound(cfg.theme+n,0,5); break;
      default: return;
    }
    modified(now);
  }
  void choose(uint32_t now) {
    if(page==Page::Edit) { page=Page::Settings; return; }
    if(page==Page::Presets) { setLevel(cfg.preset[slot],now); page=Page::Home; return; }
    if(page==Page::Join) { page=Page::Open; return; }
    if(page==Page::Open) { page=Page::Home; return; }
    if(page==Page::Network) {
      if(choice==Choice::Revoke) { page=Page::Revoke; return; }
      if(choice==Choice::Forget) { if(hasProfile) page=Page::Forget; return; }
      if(choice==Choice::Home && !hasProfile) return;
      // Reopening the QR must not drop an in-progress Wi-Fi handshake.
      if(choice==Choice::Direct && remote && !lan) { page=Page::Join; return; }
      switchNetwork(choice!=Choice::Off,choice==Choice::Home);
      return;
    }
    if(page!=Page::Settings) return;
    switch(item) {
      case Item::Remote:
#ifdef DIAL_BLE
        switchNetwork(!remote,false);
#else
        choice=remote?Choice::Off:hasProfile?Choice::Home:Choice::Direct;
        page=Page::Network;
#endif
        break;
      case Item::Memories: page=Page::Presets; break;
      case Item::Attenuate: setDim(!dim,now); page=Page::Home; break;
      case Item::Pure:
        // Keep the active attenuation, including Dim, untouched.
        switchNetwork(false,false);
        page=Page::Home; pure=true;
        break;
      case Item::Exit: page=Page::Home; break;
      default: page=Page::Edit;
    }
  }
  // Approval is consumed by the network service after a physical click.
  uint32_t approved=0;
  bool request(uint32_t number,uint32_t now) {
    if(!remote || !pairing() || !number || button.down || tapping) return false;
    challenge=number;
    pairAt=now;
    page=Page::Approve;
    approved=0;
    wake(now);
    return true;
  }
  void interact(uint32_t now,int steps,Touch event,bool click,bool hold) {
    const auto g=event.gesture;
    if(!steps && !click && !hold && g==Gesture::None) return;
    const bool wasAsleep=asleep;
    wake(now);
    if (pure) {
      if(hold) { pure=false; return; }
      if(!click && !steps) return;
    } else if(wasAsleep && !steps) {
      if(click && !muted) setMute(true,now);
      return;
    }
    if(page==Page::Approve) {
      if(click && now-pairAt<30000) approved=challenge;
      challenge=0;
      page=Page::Home;
      return;
    }
    if(page==Page::Revoke) {
      if(hold) { eraseTrust=true; approved=challenge=0; ++radioEpoch; page=Page::Home; }
      else page=Page::Network;
      return;
    }
    if(page==Page::Forget) {
      if(hold) { switchNetwork(false,false); eraseProfile=true; }
      else page=Page::Network;
      return;
    }
    if(hold) {
      if(page==Page::Presets) { cfg.preset[slot]=level; modified(now); page=Page::Home; }
      else if(home()) { item=Item::Remote; page=Page::Settings; }
      else page=Page::Home;
      return;
    }
    if(home()) {
      if(click && phase==Phase::Ready) setMute(!muted,now);
      else if(steps && phase==Phase::Ready) {
        int next=rate.turn(level,steps,now);
        if(cfg.speed==0) next=int(level)-steps;
        if(cfg.speed==2 && (steps<0 || level>20) && rate.medium>=2) {
          next-=steps;
          if(steps>0 && next<20) next=20;
        }
        setLevel(next,now);
      } else if(!pure) {
        if(g==Gesture::Hold) {
          if(!remote) switchNetwork(true,hasProfile);
          else page=lan?Page::Open:Page::Join;
        }
        if(g==Gesture::Double) asleep=true;
        if(g==Gesture::Down && phase==Phase::Ready) setDim(!dim,now);
        if(g==Gesture::Up) page=Page::Presets;
        if(g==Gesture::Left || g==Gesture::Right) {
          cfg.theme=(cfg.theme+(g==Gesture::Left?1:5))%6;
          modified(now);
        }
        if(g==Gesture::Tap && event.y>120) {item=Item::Remote;page=Page::Settings;}
      }
      return;
    }
    rate={};
    bool tap=g==Gesture::Tap || g==Gesture::Double;
    if(g==Gesture::Right || (tap && event.y>120 && !pairing())) {
      page=page==Page::Edit?Page::Settings:Page::Home;
      return;
    }
    if(pairing()) {
      if(click || tap || g==Gesture::Left || steps) choose(now);
      return;
    }
    if(page==Page::Presets && g==Gesture::Hold) {
      cfg.preset[slot]=level;
      modified(now);
      page=Page::Home;
      return;
    }
    if(g==Gesture::Up) steps=1;
    if(g==Gesture::Down) steps=-1;
    if(tap) {
      if(event.y < -45) steps=-1;
      else if(event.y > 45) steps=1;
      else if(page==Page::Edit && (event.x<-80 || event.x>80)) steps=event.x>0?1:-1;
      else click=true;
    }
    if(click) choose(now);
    else if(steps) {
      if(page==Page::Network) {
        constexpr int n=int(Choice::Count);
        choice=Choice((int(choice)+n+steps%n)%n);
      }
      if(page==Page::Edit) adjust(steps,now);
      if(page==Page::Settings) {
        const int n=int(Item::Count);
        item=Item((int(item)+n+steps%n)%n);
      }
      if(page==Page::Presets) slot=(slot+3+steps%3)%3;
    }
  }
  void inputs(uint32_t now,bool pressed,int steps,Touch touch) {
    bool click=false,hold=false;
    if(!armed) {
      if(!pressed && !button.down) armed=true;
    } else if(button.down) {
      if(!tapping) {tapAt=now;tapping=true;}
      if(steps) armed=tapping=false;
      else if(now-tapAt>=800) { hold=true; armed=tapping=false; }
    } else if(tapping) {
      tapping=false;
      click=!steps && now-tapAt<700;
    }
    if(pressed || button.down || click || hold) { rate={}; steps=0; touch={}; }
    if(page==Page::Approve && now-pairAt>=30000) {
      challenge=0; page=Page::Home; armed=tapping=false; wake(now); return;
    }
    if(steps>255) steps=255;
    if(steps<-255) steps=-255;
    interact(now,steps,touch,click,hold);
    const uint32_t timeout=cfg.theme==5?5000:cfg.timeout();
    if(!home() && now-activeAt>=90000) {page=Page::Home; wake(now);}
    if(home() && timeout && now-activeAt>=timeout) asleep=true;
  }
  template<class Bus>
  void tick(Bus &bus, uint32_t now, bool pressed, int steps, Touch touch={}) {
    if(phase==Phase::Fault && error!=Error::Link) return;
    button.changed(pressed,now);
    const Link link=bus.sampleLink();
    if(phase==Phase::Fault) {
      recoverLink(link,now,pressed,steps);
      return;
    }
    if(link==Link::Invalid) {stop(Error::Link);return;}
    if(link==Link::Low) {
      if(phase!=Phase::Waiting) {
        level=cfg.clamp(atBoot(level));
        phase=Phase::Waiting;
        muted=true;
        ladder={}; syncCount=0;
        disconnect(); wake(now);
        armed=tapping=merging=cooling=false;
        rate={};
      }
      stable=false;
      inputs(now,pressed,steps,touch);
      return;
    }
    if(phase==Phase::Waiting) {
      if(!stable) { stable=true; since=now; }
      if(now-since<settleMs) {inputs(now,pressed,steps,touch);return;}
      phase=Phase::Sync;
      page=Page::Home; challenge=0; armed=tapping=false; rate={};
      dim=pure=asleep=false; wake(now);
    }
    if(phase==Phase::Ready) {
      inputs(now,pressed,steps,touch);
      if(merging && now-turnedAt>=mergeMs) merging=false;
      if(merging && !muted) return;
    }
    if (cooling && now - lastOff < offMs) return;
    cooling = false;
    Action action{};
    if (!ladder.next(target(), action)) return;
    if (!relay_probe::pulse(bus, action.index(), action.side(), duration)) {
      stop(Error::Pulse);
      return;
    }
    lastOff = bus.nowMs();
    cooling = true;
    ladder.commit(action);
    ++pulses;
    if (phase == Phase::Sync) {
      ++syncCount;
      if (ladder.at(quiet)) { phase=Phase::Ready; wake(now); }
    }
  }
  bool shouldSave(uint32_t now) const {
    return memoryOK && phase == Phase::Ready && !muted && !dim && ladder.at(level) &&
           !cooling && !merging && !button.down && level != stored && now - turnedAt >= saveMs;
  }
  void saved(bool ok) {
    memoryOK = ok;
    if (ok) stored = level;
  }
 private:
  // CS bias is not a supply sensor. The operator must switch V2 off.
  // Never clock the bus here, even during release or a cancelled retry.
  bool checkingLow=false;
  uint32_t retryAt=0;
  void recoverLink(Link link,uint32_t now,bool pressed,int steps) {
    if(link!=Link::Low || steps) {
      retry=Retry::Blocked;
      checkingLow=false;
      return;
    }
    switch(retry) {
      case Retry::Blocked:
        if(pressed || button.down) checkingLow=false;
        else if(!checkingLow) { checkingLow=true; retryAt=now; }
        else if(now-retryAt>=1000) retry=Retry::Ready;
        return;
      case Retry::Ready:
        if(button.down && pressed) { retryAt=now; retry=Retry::Holding; }
        return;
      case Retry::Holding:
        if(!pressed) { retry=Retry::Blocked; checkingLow=false; }
        else if(now-retryAt>=2000) retry=Retry::Release;
        return;
      case Retry::Release:
        if(pressed || button.down) return;
        break;
    }
    error=Error::None;
    phase=Phase::Waiting;
    retry=Retry::Blocked;
    checkingLow=stable=armed=tapping=merging=cooling=false;
    muted=true;
    syncCount=0;
    ladder={};
    rate={};
    level=cfg.clamp(atBoot(level));
    if(autoHome && hasProfile && !eraseProfile && !eraseTrust && !trustError && !storageError) {
      switchNetwork(true,true);
      page=Page::Home;
    }
    wake(now);
  }
  unsigned stored = firstStart;
  bool stable = false, armed = false, tapping = false, merging = false, cooling = false;
  uint32_t since = 0, lastOff = 0, turnedAt = 0, tapAt = 0;
  Button button;
  TurnRate rate;
};
}
