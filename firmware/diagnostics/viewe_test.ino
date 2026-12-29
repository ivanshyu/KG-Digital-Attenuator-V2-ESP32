// VieweSmart MD50ET. See README for external CS bias and power sequence.
#include <Arduino.h>
#include <soc/gpio_reg.h>
#include <esp_display_panel.hpp>
#include <lvgl.h>
#include "lvgl_v8_port.h"
#include "controls.h"
#include "scope_id.h"
#include "zero_frame.h"
#include "stage_test.h"
#include <atomic>
#include <driver/gpio.h>

#if !CONFIG_IDF_TARGET_ESP32S3 || !ARDUINO_USB_CDC_ON_BOOT || !ARDUINO_USB_MODE
#error "Select ESP32-S3 with USB CDC on boot and Hardware CDC and JTAG."
#endif
#if defined(BOARD_HAS_PIN_REMAP) && !defined(BOARD_USES_HW_GPIO_NUMBERS)
#error "Select By GPIO number (legacy)."
#endif
#if LVGL_VERSION_MAJOR != 8 || LV_COLOR_DEPTH != 16 || !LV_COLOR_16_SWAP
#error "Use LVGL 8.4.0 and the sketch's lv_conf.h."
#endif

constexpr int PIN_A = 6, PIN_B = 5, PIN_PRESS = 0;
constexpr uint32_t MINT = 0x59E1BE, GOLD = 0xF4BD66, WHITE = 0xF3F6F9, GREY = 0x95A8BA;
esp_lcd_panel_io_handle_t panelIo = nullptr;
TestState state;
Button button;
ScopeId scope;
std::atomic<bool> scopeRequested{false};

// Set stageMode=false to rebuild the individual relay test.
constexpr bool stageMode = true;
constexpr bool linkMode = true;
struct LinkBus {
  static constexpr gpio_num_t cs = GPIO_NUM_44, clk = GPIO_NUM_40, din = GPIO_NUM_39;
  bool begin() {
    // Keep active outputs low before the V2 supply is enabled. Use a weak
    // pull-down on released CS to detect a missing external bias.
    pinMode(cs, INPUT_PULLDOWN);
    if (gpio_set_level(cs, 1) != ESP_OK ||
        gpio_set_direction(cs, GPIO_MODE_INPUT_OUTPUT_OD) != ESP_OK) return false;
    for (auto pin : {din, clk}) {
      pinMode(pin, INPUT_PULLDOWN);
      if (gpio_set_level(pin, 0) != ESP_OK ||
          gpio_set_direction(pin, GPIO_MODE_INPUT_OUTPUT) != ESP_OK) return false;
    }
    return true;
  }
  void select(bool on) { gpio_set_level(cs, !on); }
  uint32_t nowUs() const { return micros(); }
  void data(bool high) { gpio_set_level(din, high); }
  bool matches(bool high, bool value) const {
    return !gpio_get_level(cs) && gpio_get_level(clk) == high && gpio_get_level(din) == value;
  }
  void clock(bool high) { gpio_set_level(clk, high); }
  void waitUs(unsigned us) { delayMicroseconds(us); }
  bool idle() const { return gpio_get_level(cs) && !gpio_get_level(clk) && !gpio_get_level(din); }
  bool selectedLow() const { return !gpio_get_level(cs) && !gpio_get_level(clk) && !gpio_get_level(din); }
  bool selectedHigh() const { return !gpio_get_level(cs) && gpio_get_level(clk) && !gpio_get_level(din); }
};
LinkBus linkBus;
relay_probe::Test linkTest;
stage_test::Test group;

// Keep the original weak-pull identification program available for other adapters.
constexpr bool identifyOnly = false;
struct ProbeBus {
  void write(int pin, bool high) { gpio_set_level(gpio_num_t(pin), high); }
  void waitUs(unsigned us) { delayMicroseconds(us); }
};

void serviceFrame() {
  using namespace zero_frame;
  static bool active = false;
  static uint32_t start = 0, last = 0;
  static bool timedOut = false;
  const uint32_t now = millis();
  const bool requested = scopeRequested.load();
  if (!requested) timedOut = false;
  if (active && now - start >= ScopeId::durationMs) timedOut = requested;
  if (!requested || timedOut) {
    if (active) {
      // Only release between full frames, with select high and clock/data low.
      pinMode(clockPin, INPUT);
      pinMode(dataPin, INPUT);
      pinMode(selectPin, INPUT);
      active = false;
    }
    return;
  }
  ProbeBus bus;
  if (!active) {
    // Preload output latches while the pins are still inputs.
    for (int pin : {selectPin, clockPin, dataPin}) {
      pinMode(pin, INPUT);
      bus.write(pin, pin == selectPin);
      gpio_set_direction(gpio_num_t(pin), GPIO_MODE_OUTPUT);
    }
    start = last = now;
    active = true;
  }
  if (now - last >= 20) {
    last = now;
    zero_frame::send(bus);
  }
}


// A high-impedance scope can observe the alternating internal pulls.
void serviceIdentification() {
  constexpr gpio_num_t pins[] = {GPIO_NUM_40, GPIO_NUM_39, GPIO_NUM_44};
  static bool active = false;
  static uint32_t start = 0;
  static uint8_t previous = 0xff;
  const bool requested = scopeRequested.load();
  if (!requested) {
    if (active) {
      for (auto pin : pins) gpio_set_pull_mode(pin, GPIO_FLOATING);
      active = false;
    }
    return;
  }
  if (!active) {
    for (auto pin : pins) pinMode(pin, INPUT);
    start = millis();
    previous = 0xff;
    active = true;
  }
  const uint32_t elapsed = millis() - start;
  if (elapsed >= ScopeId::durationMs) {
    if (previous != 0xff) {
      for (auto pin : pins) gpio_set_pull_mode(pin, GPIO_FLOATING);
      previous = 0xff;
    }
    return;
  }
  const uint8_t mask = ScopeId::levels(elapsed);
  for (unsigned i = 0; i < 3; ++i) {
    if (previous == 0xff || ((mask ^ previous) & (1u << i)))
      gpio_set_pull_mode(pins[i], (mask & (1u << i)) ? GPIO_PULLUP_ONLY : GPIO_PULLDOWN_ONLY);
  }
  previous = mask;
}
lv_obj_t *dial, *levelLabel, *activity, *statusLabel, *counts[4];
lv_obj_t *relayTitle, *relayDriver, *relayProgress, *relayHint;
uint32_t lastAction;
bool dimmed = false;

// Read both adjacent GPIOs in one register access. No LVGL or USB in the ISR.
portMUX_TYPE knobMux = portMUX_INITIALIZER_UNLOCKED;
Encoder knob(0);
Rotation captured;
uint32_t firstStepUs = 0;
bool pending = false;
uint32_t renderStartUs = 0, lastTurnUs = 0, peakTurnUs = 0;
bool renderingTurn = false;
unsigned frames = 0;

uint8_t readKnob() {
  static_assert(PIN_A == PIN_B + 1, "Encoder GPIOs must be adjacent");
  return (REG_READ(GPIO_IN_REG) >> PIN_B) & 3;
}

void ARDUINO_ISR_ATTR captureEdge() {
  portENTER_CRITICAL_ISR(&knobMux);
  int step = knob.update(readKnob());
  if (step) {
    if (!pending) firstStepUs = micros();
    pending = true;
    captured.turn(step);
  }
  portEXIT_CRITICAL_ISR(&knobMux);
}

// LVGL has submitted the refreshed areas. The physical scanout may finish later.
void frameDone(lv_disp_drv_t *, uint32_t, uint32_t) {
  ++frames;
  if (!renderingTurn) return;
  lastTurnUs = micros() - renderStartUs;
  if (lastTurnUs > peakTurnUs) peakTurnUs = lastTurnUs;
  renderingTurn = false;
}

void brightness(uint8_t level) {
  // SH8601 write display brightness, QSPI framing used by the DAM panel.
  if (panelIo) esp_lcd_panel_io_tx_param(panelIo, (0x02UL << 24) | (0x51UL << 8), &level, 1);
}

void checkIdle(lv_timer_t *) {
  const bool idle = millis() - lastAction >= 60000;
  if (idle != dimmed) {
    brightness(idle ? 0x18 : 0x8c);
    dimmed = idle;
  }
}

lv_obj_t *makeLabel(const char *text, const lv_font_t *font, uint32_t color, int x, int y) {
  lv_obj_t *obj = lv_label_create(lv_scr_act());
  lv_obj_set_style_text_font(obj, font, 0);
  lv_obj_set_style_text_color(obj, lv_color_hex(color), 0);
  lv_label_set_text(obj, text);
  // The 466-pixel circle starts at column 6 in the 472-pixel frame.
  lv_obj_align(obj, LV_ALIGN_CENTER, x + 3, y);
  return obj;
}

void renderStages() {
  using stage_test::Menu;
  using stage_test::Status;
  static unsigned last = 999, progress = 999;
  static Menu menu = Menu::Combo;
  if (last != group.pos || menu != group.menu) {
    last = group.pos;
    menu = group.menu;
    const unsigned count = stage_test::size(menu);
    if (menu == Menu::All) lv_label_set_text(relayTitle, "V2    /    ALL CODES");
    else lv_label_set_text_fmt(relayTitle, "%s    /    %u OF %u", stage_test::name(menu), last + 1, count);
    lv_label_set_text_fmt(levelLabel, "CODE %03u", group.code());
    if (!group.code()) lv_label_set_text(activity, last ? "RETURN TO BYPASS" : "BYPASS TARGET");
    else if (menu == Menu::All) lv_label_set_text(activity, "CUSTOM TARGET");
    else if (menu == Menu::Combo && last > 1) lv_label_set_text_fmt(activity, "RS0 - RS%u", last - 1);
    else lv_label_set_text_fmt(activity, "RS%u ONLY", last - 1);
    const unsigned half = group.code();
    lv_label_set_text_fmt(relayDriver, "CH 1-4   /   %u.%u dB NOM", half / 2, half % 2 * 5);
    lv_arc_set_range(dial, 0, count - 1);
    lv_arc_set_value(dial, last);
  }
  if (progress != group.sent) {
    progress = group.sent;
    lv_label_set_text_fmt(relayProgress, "SENT   %u / 16", progress);
  }
  const char *label = stage_test::label(group.status);
  if (strcmp(lv_label_get_text(statusLabel), label)) {
    lv_label_set_text(statusLabel, label);
    const bool error = group.status == Status::Fault || group.status == Status::InitFailed;
    lv_obj_set_style_text_color(statusLabel, lv_color_hex(error ? 0xff716b :
        (group.status == Status::Sent ? MINT : GOLD)), 0);
  }
  if (strcmp(lv_label_get_text(relayHint), group.hint())) lv_label_set_text(relayHint, group.hint());
}

void renderRelay() {
  if (stageMode) { renderStages(); return; }
  static unsigned lastIndex = relay_probe::count;
  static uint16_t lastMask = 0;
  const unsigned index = linkTest.index();
  const auto &target = linkTest.target();
  const bool changed = lastIndex != index;
  if (changed) {
    lv_label_set_text_fmt(relayTitle, "V2    /    RELAY %02u OF 16", index + 1);
    lv_label_set_text_fmt(levelLabel, "%s   /   RS%u", target.id, target.rs);
    lv_label_set_text(activity, target.channels);
    lv_label_set_text_fmt(relayDriver, "DRV %c    A%u   B%u", target.driver, target.outA, target.outB);
    lv_arc_set_value(dial, index + 1);
    lastIndex = index;
  }
  if (changed || lastMask != linkTest.sentMask()) {
    lastMask = linkTest.sentMask();
    lv_label_set_text_fmt(relayProgress, "AB SENT   %u / 16", linkTest.sentCount());
    lv_obj_set_style_text_color(relayProgress, lv_color_hex(
        lastMask & (1u << index) ? MINT : GREY), 0);
  }
  const char *label = relay_probe::label(linkTest.status);
  if (strcmp(lv_label_get_text(statusLabel), label)) {
    lv_label_set_text(statusLabel, label);
    const bool fault = linkTest.status == relay_probe::Status::Fault ||
                       linkTest.status == relay_probe::Status::InitFailed;
    lv_obj_set_style_text_color(statusLabel, lv_color_hex(fault ? 0xff716b :
        (linkTest.status == relay_probe::Status::Done ? MINT : GOLD)), 0);
  }
  if (strcmp(lv_label_get_text(relayHint), linkTest.hint()))
    lv_label_set_text(relayHint, linkTest.hint());
}

// Only the LVGL task updates widgets after setup. Do not invalidate unchanged labels.
void renderEvent(const char *event) {
  static TestState shown;
  static bool first = true, showingScope = false;
  lastAction = millis();
  checkIdle(nullptr);
  if (linkMode) { renderRelay(); return; }
  if (strcmp(lv_label_get_text(activity), event)) lv_label_set_text(activity, event);
  if (first || shown.level != state.level) {
    lv_label_set_text_fmt(levelLabel, "%d", state.level);
    lv_arc_set_value(dial, state.level);
  }
  const unsigned values[] = {state.ccw, state.cw, state.presses, state.touches};
  const unsigned previous[] = {shown.ccw, shown.cw, shown.presses, shown.touches};
  for (int i = 0; i < 4; ++i) {
    if (!first && values[i] == previous[i]) continue;
    lv_label_set_text_fmt(counts[i], "%u", values[i]);
    if (first || !previous[i])
      lv_obj_set_style_text_color(counts[i], lv_color_hex(values[i] ? MINT : GREY), 0);
  }
  if (scope.enabled) {
    if (!showingScope) {
      lv_label_set_text(statusLabel, identifyOnly ? "SCOPE ON" : "32 ZERO");
      lv_obj_set_style_text_color(statusLabel, lv_color_hex(GOLD), 0);
    }
  } else if (first || showingScope || shown.complete() != state.complete()) {
    lv_label_set_text(statusLabel, state.complete() ? "4 / 4 SEEN" : "TEST MODE");
    lv_obj_set_style_text_color(statusLabel, lv_color_hex(state.complete() ? MINT : GOLD), 0);
  }
  showingScope = scope.enabled;
  shown = state;
  first = false;
}

void serviceControls(lv_timer_t *) {
  portENTER_CRITICAL(&knobMux);
  const bool turned = pending;
  // Counters preserve rapid turns even when the old 0..255 test level saturates.
  const unsigned cw = captured.cw - state.cw, ccw = captured.ccw - state.ccw;
  const int steps = stageMode ? int(cw) - int(ccw)
      : int(cw % relay_probe::count) - int(ccw % relay_probe::count);
  if (turned) {
    static_cast<Rotation &>(state) = captured;
    if (!renderingTurn) renderStartUs = firstStepUs;
    renderingTurn = true;
    pending = false;
  }
  portEXIT_CRITICAL(&knobMux);
  const uint32_t now = millis();
  const bool changed = button.changed(digitalRead(PIN_PRESS) == LOW, now);
  if (linkMode) {
    if (stageMode) {
      const auto before = group.status;
      const unsigned sent = group.sent;
      if (changed && button.down) ++state.presses;
      group.tick(linkBus, button.down, now, steps, turned);
      if (before != group.status || sent != group.sent || changed || turned)
        renderEvent(group.hint());
      return;
    }
    const auto before = linkTest.status;
    if (changed && button.down) ++state.presses;
    linkTest.tick(linkBus, button.down, now, steps, turned);
    if (before != linkTest.status || changed || turned) {
      renderEvent(linkTest.hint());
    }
    return;
  }
  const bool wasEnabled = scope.enabled;
  scope.update(button.down, now);
  if (scope.enabled != wasEnabled) scopeRequested.store(scope.enabled);
  const char *mode = identifyOnly ? "25 / 50 / 100 Hz" : "4 x 8 CLOCKS";
  if (changed) {
    if (button.down) ++state.presses;
    renderEvent(scope.enabled ? mode : (button.down ? "PRESSED" : "RELEASED"));
  } else if (scope.enabled != wasEnabled) {
    renderEvent(scope.enabled ? mode : "SCOPE OFF");
  } else if (turned) {
    renderEvent(state.direction > 0 ? "CW   +1" : "CCW   -1");
  }
}

void onTouch(lv_event_t *) {
  lv_point_t p;
  lv_indev_get_point(lv_indev_get_act(), &p);
  ++state.touches;
  char event[36];
  snprintf(event, sizeof(event), "TOUCH  %d, %d", p.x, p.y);
  renderEvent(linkMode ? linkTest.hint() : event);
}

void createScreen() {
  lv_disp_set_rotation(lv_disp_get_default(), LV_DISP_ROT_180);
  lv_obj_t *screen = lv_scr_act();
  lv_obj_clear_flag(screen, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(screen, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_scrollbar_mode(screen, LV_SCROLLBAR_MODE_OFF);
  lv_obj_set_style_bg_color(screen, lv_color_black(), 0);
  lv_obj_add_event_cb(screen, onTouch, LV_EVENT_PRESSED, nullptr);

  dial = lv_arc_create(screen);
  lv_obj_remove_style_all(dial);
  lv_obj_clear_flag(dial, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_size(dial, 416, 416);
  lv_obj_align(dial, LV_ALIGN_CENTER, 3, 0);
  lv_arc_set_rotation(dial, 135);
  lv_arc_set_bg_angles(dial, 0, 270);
  lv_arc_set_range(dial, 0, linkMode ? relay_probe::count : 255);
  lv_obj_set_style_arc_width(dial, 9, LV_PART_MAIN);
  lv_obj_set_style_arc_width(dial, 9, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(dial, lv_color_hex(0x203340), LV_PART_MAIN);
  lv_obj_set_style_arc_color(dial, lv_color_hex(MINT), LV_PART_INDICATOR);
  lv_obj_set_style_arc_rounded(dial, true, LV_PART_INDICATOR);

  if (linkMode) {
    relayTitle = makeLabel("", &lv_font_montserrat_18, GREY, 0, -144);
    levelLabel = makeLabel("", &lv_font_montserrat_48, WHITE, 0, -90);
    activity = makeLabel("", &lv_font_montserrat_22, MINT, 0, -42);
    relayDriver = makeLabel("", &lv_font_montserrat_18, GREY, 0, -8);
    statusLabel = makeLabel("", &lv_font_montserrat_28, GOLD, 0, 43);
    relayHint = makeLabel("", &lv_font_montserrat_18, WHITE, 0, 85);
    relayProgress = makeLabel("", &lv_font_montserrat_18, GREY, 0, 143);
  } else {
    makeLabel("VIEWE   /   V2", &lv_font_montserrat_18, GREY, 0, -138);
    levelLabel = makeLabel("", &lv_font_montserrat_48, WHITE, 0, -79);
    activity = makeLabel("", &lv_font_montserrat_22, GOLD, 0, -21);
    const char *names[] = {"CCW", "CW", "PRESS", "TOUCH"};
    for (int i = 0; i < 4; ++i) {
      const int x = (2 * i - 3) * 42;
      makeLabel(names[i], &lv_font_montserrat_18, GREY, x, 39);
      counts[i] = makeLabel("", &lv_font_montserrat_22, GREY, x, 74);
    }
    statusLabel = makeLabel("", &lv_font_montserrat_18, GOLD, 0, 150);
  }
  renderEvent(linkMode ? linkTest.hint() : "TURN  /  PRESS  /  TAP");
  lv_disp_get_default()->driver->monitor_cb = frameDone;
  lv_timer_create(serviceControls, 5, nullptr);
  lv_timer_create(checkIdle, 1000, nullptr);
}

void setup() {
  Serial.begin(115200);  // Native USB only. Never wait for a monitor.
  if (linkMode && !linkBus.begin()) {
    group.status = stage_test::Status::InitFailed;
    linkTest.status = relay_probe::Status::InitFailed;
  }
  pinMode(PIN_A, INPUT_PULLUP);
  pinMode(PIN_B, INPUT_PULLUP);
  pinMode(PIN_PRESS, INPUT_PULLUP);
  // Construct after the library's default board configuration is initialized.
  static esp_panel::board::Board panel;
  if (!panel.begin() || !panel.getLCD() || !panel.getTouch()) {
    for (;;) { Serial.println("ERROR: MD50ET display/touch init"); delay(1500); }
  }
  panelIo = panel.getLCD()->getBus()->getControlPanelHandle();
  brightness(0x8c);
  if (!lvgl_port_init(panel.getLCD(), panel.getTouch()) || !lvgl_port_lock(-1)) {
    for (;;) { Serial.println("ERROR: LVGL init"); delay(1500); }
  }
  knob = Encoder(readKnob());
  attachInterrupt(PIN_A, captureEdge, CHANGE);
  attachInterrupt(PIN_B, captureEdge, CHANGE);
  createScreen();
  lvgl_port_unlock();
}

void loop() {
  if (!linkMode) {
    if (identifyOnly) serviceIdentification();
    else serviceFrame();
  }
  // USB diagnostics are opt-in and never hold the GUI lock while writing.
  if (Serial.available() && Serial.read() == '?' && lvgl_port_lock(-1)) {
    const TestState snapshot = state;
    if (linkMode && stageMode) {
      const auto batch = group;
      lvgl_port_unlock();
      Serial.printf("V2-STAGES mode=%s code=%u fine=%u sent=%u last_us=%u enc=rev2 CW=%u CCW=%u menu=%s step=%u/%u\n",
                    stage_test::label(batch.status), batch.code(), unsigned(batch.menu == stage_test::Menu::All),
                    batch.sent, unsigned(batch.lastUs), snapshot.cw, snapshot.ccw,
                    stage_test::name(batch.menu), batch.pos+1, stage_test::size(batch.menu));
      return;
    }
    const auto result = linkTest.status;
    const auto &target = linkTest.target();
    const unsigned index = linkTest.index(), sent = linkTest.sentMask();
    const unsigned aUs = linkTest.aUs, bUs = linkTest.bUs, retries = linkTest.retries;
    const unsigned n = frames, last = lastTurnUs, peak = peakTurnUs;
    lvgl_port_unlock();
    portENTER_CRITICAL(&knobMux);
    const unsigned invalid = knob.invalid;
    portEXIT_CRITICAL(&knobMux);
    Serial.printf("V2-IRQ mode=%s a_us=%u b_us=%u retries=%u scope=%u level=%d CCW=%u CW=%u PRESS=%u TOUCH=%u invalid=%u frames=%u last_us=%u peak_us=%u"
                  " relay=%s index=%u rs=%u driver=%c out_a=%u out_b=%u sent_mask=%04X enc=rev2\n",
                  linkMode ? relay_probe::label(result) : (identifyOnly ? "id" : "zero32"), aUs, bUs, retries, unsigned(scopeRequested.load()), snapshot.level, snapshot.ccw, snapshot.cw, snapshot.presses, snapshot.touches,
                  invalid, n, last, peak, linkMode ? target.id : "-", index + 1, target.rs,
                  target.driver, target.outA, target.outB, sent);
  }
  delay(scopeRequested.load() ? 1 : 10);
}
