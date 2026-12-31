// VieweSmart MD50ET. See README for external CS bias and power sequence.
#include <Arduino.h>
#include <soc/gpio_reg.h>
#include <esp_display_panel.hpp>
#include <lvgl.h>
#include "lvgl_v8_port.h"
#include "controls.h"
#include "wifi_remote.h"
#include "face.h"
#include <Preferences.h>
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
struct LinkBus {
  using Pins = volume::LinkPins;
  static constexpr auto cs = gpio_num_t(Pins::cs), clk = gpio_num_t(Pins::clk), din = gpio_num_t(Pins::din);
  volume::Link sampleLink() const { return Pins::classify(REG_READ(GPIO_IN1_REG)); }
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
  uint32_t nowMs() const { return millis(); }
  void select(bool on) { gpio_set_level(cs, !on); }
  uint32_t nowUs() const { return micros(); }
  void data(bool high) { gpio_set_level(din, high); }
  bool matches(bool high, bool value) const {
    return Pins::selected(REG_READ(GPIO_IN1_REG),high,value);
  }
  void clock(bool high) { gpio_set_level(clk, high); }
  void waitUs(unsigned us) { delayMicroseconds(us); }
  bool idle() const { return sampleLink()==volume::Link::Idle; }
  bool selectedLow() const { return matches(false,false); }
  bool selectedHigh() const { return matches(true,false); }
};
LinkBus linkBus;
remote::Server server;
volume::Touch touchEvent;

esp_lcd_panel_io_handle_t panelIo = nullptr;
portMUX_TYPE knobMux = portMUX_INITIALIZER_UNLOCKED;
Encoder knob(0);
int pending = 0;
portMUX_TYPE displayMux = portMUX_INITIALIZER_UNLOCKED;
volume::Controller controller;
remote::Channel displayed;
Preferences memory;
face::Dial dial;

uint8_t ARDUINO_ISR_ATTR readKnob() {
  static_assert(PIN_A == PIN_B + 1, "Adjacent encoder pins required");
  return (REG_READ(GPIO_IN_REG) >> PIN_B) & 3;
}
void ARDUINO_ISR_ATTR captureEdge() {
  portENTER_CRITICAL_ISR(&knobMux);
  pending += knob.update(readKnob());
  portEXIT_CRITICAL_ISR(&knobMux);
}
remote::Channel remote::snapshot() {
  portENTER_CRITICAL(&displayMux);
  const auto value=displayed;
  portEXIT_CRITICAL(&displayMux);
  return value;
}
void remote::updateRadio(const Radio &r) {
  portENTER_CRITICAL(&displayMux);
  displayed.radio=r;
  portEXIT_CRITICAL(&displayMux);
}
void publish() {
  portENTER_CRITICAL(&displayMux);
  displayed.state=controller;
  displayed.approved=controller.approved;
  portEXIT_CRITICAL(&displayMux);
}

// Controller is the only task allowed to clock the relay drivers or save settings.
// The network task exchanges fixed-size messages only between pulses.
void service(void *) {
  for (;;) {
    portENTER_CRITICAL(&knobMux);
    const int steps = pending;
    pending = 0;
    const auto event=touchEvent;
    touchEvent={};
    portEXIT_CRITICAL(&knobMux);
    controller.tick(linkBus,millis(),digitalRead(PIN_PRESS) == LOW,steps,event);
    server.consume(controller,millis());
#ifndef DIAL_BLE
    server.persist(controller,memory);
#endif
    publish();
    server.acknowledge();
    if (controller.shouldSave(millis()))
      controller.saved(memory.putUChar("code",controller.level) == 1);
    if (controller.settingsDue(millis())) {
      controller.memoryOK=memory.putBytes("options",&controller.cfg,sizeof(controller.cfg))==sizeof(controller.cfg);
      controller.dirty=false;
    }
    vTaskDelay(2);
  }
}
void brightness(uint8_t level) {
  if (panelIo) esp_lcd_panel_io_tx_param(panelIo, (0x02UL << 24) | (0x51UL << 8), &level, 1);
}

void render(lv_timer_t *) {
  static volume::Tracker tracker;
  static int prior=-1;
  auto *input=lv_indev_get_next(nullptr);
  if(input && lv_indev_get_type(input)==LV_INDEV_TYPE_POINTER) {
    lv_point_t p;
    lv_indev_get_point(input,&p);
    auto gesture=tracker.sample(input->proc.state==LV_INDEV_STATE_PRESSED,p.x-239,p.y-233,millis());
    if(gesture.gesture!=volume::Gesture::None) {
      portENTER_CRITICAL(&knobMux);
      touchEvent=gesture;
      portEXIT_CRITICAL(&knobMux);
    }
  }
  const auto view=remote::snapshot();
  const auto &s=view.state;
  int power=s.dark()?0:s.cfg.brightness*22;
  if(s.phase==volume::Phase::Fault) power=142;
  if(power!=prior) { brightness(power); prior=power; }
  dial.show(s,view.radio);
}

void setup() {
  Serial.begin(115200);
  if (!linkBus.begin()) controller.stop(volume::Error::Pins);
  controller.memoryOK = memory.begin("v2-volume",false);
  volume::Settings settings;
  if(controller.memoryOK && memory.isKey("options")) {
    if(memory.getBytes("options",&settings,sizeof(settings))!=sizeof(settings) || !settings.valid()) {
      controller.memoryOK=false;
      settings={};
    }
  }
  controller.start(controller.memoryOK ? memory.getUChar("code",volume::firstStart) : volume::firstStart,settings);
  server.begin();
#ifndef DIAL_BLE
  server.restore(controller,memory);
#endif
  publish();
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

  lv_disp_set_rotation(lv_disp_get_default(), LV_DISP_ROT_180);
  dial.create();
  render(nullptr);
  lv_timer_create(render,10,nullptr);
  lvgl_port_unlock();
  if (xTaskCreatePinnedToCore(service,"v2-relays",8192,nullptr,6,nullptr,1) != pdPASS) {
    controller.stop(volume::Error::Task);
    publish();
  }
}

void loop() {
  server.poll();
  if (Serial.available() && Serial.read() == '?') {
    const auto view=remote::snapshot();
    const auto s=view.state;
    Serial.printf(
#ifdef DIAL_BLE
                  "V2-VOL v1.5 state="
#else
                  "V2-VOL v1.5.5 state="
#endif
                  "%s code=%u target=%u mute=%u sync=%u sent=%u last_us=%u "
                  "known=%02X/%02X commanded=%u/%u err=%u memory=%u busy=%u page=%u theme=%u wifi=%u limit=%u dim=%u"
#ifndef DIAL_BLE
                  " trusted=%u trusterr=%u apcfg=%u clients=%u leases=%u last_disc=%u"
#endif
                  "\n",
        face::status(s),unsigned(s.level),unsigned(s.target()),unsigned(s.muted),s.syncCount,
        s.pulses,unsigned(s.duration),unsigned(s.ladder.known[0]),unsigned(s.ladder.known[1]),
        unsigned(s.ladder.code[0]),unsigned(s.ladder.code[1]),unsigned(s.error),unsigned(s.memoryOK),
        unsigned(s.busy()),unsigned(s.page),unsigned(s.cfg.theme),unsigned(view.radio.ready),
        unsigned(s.cfg.limit),unsigned(s.dim)
#ifndef DIAL_BLE
        ,unsigned(s.trusted),unsigned(s.trustError),unsigned(view.radio.verified),unsigned(view.radio.clients),unsigned(view.radio.leases),
        unsigned(view.radio.lastDisconnect)
#endif
    );
  }
  delay(10);
}
