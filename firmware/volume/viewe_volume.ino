// VieweSmart MD50ET. See README for external CS bias and power sequence.
#include <Arduino.h>
#include <soc/gpio_reg.h>
#include <esp_display_panel.hpp>
#include <lvgl.h>
#include "lvgl_v8_port.h"
#include "controls.h"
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
  uint32_t nowMs() const { return millis(); }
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

esp_lcd_panel_io_handle_t panelIo = nullptr;
portMUX_TYPE knobMux = portMUX_INITIALIZER_UNLOCKED;
Encoder knob(0);
int pending = 0;
portMUX_TYPE displayMux = portMUX_INITIALIZER_UNLOCKED;
volume::Controller controller;
volume::State displayed;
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
void publish() {
  portENTER_CRITICAL(&displayMux);
  displayed = controller;
  portEXIT_CRITICAL(&displayMux);
}
volume::State snapshot() {
  portENTER_CRITICAL(&displayMux);
  const auto state = displayed;
  portEXIT_CRITICAL(&displayMux);
  return state;
}

// Sole owner of the bus and preferences. UI and USB cannot block pulse release.
void service(void *) {
  for (;;) {
    portENTER_CRITICAL(&knobMux);
    const int steps = pending;
    pending = 0;
    portEXIT_CRITICAL(&knobMux);
    controller.tick(linkBus,millis(),digitalRead(PIN_PRESS) == LOW,steps);
    publish();
    if (controller.shouldSave(millis()))
      controller.saved(memory.putUChar("code",controller.level) == 1);
    vTaskDelay(2);
  }
}
void brightness(uint8_t level) {
  // SH8601 write display brightness, QSPI framing used by the DAM panel.
  if (panelIo) esp_lcd_panel_io_tx_param(panelIo, (0x02UL << 24) | (0x51UL << 8), &level, 1);
}


void render(lv_timer_t *) {
  static bool dimmed = false;
  static uint32_t last = millis();
  static volume::State prev;
  const auto state = snapshot();
  if (state.phase != prev.phase || state.level != prev.level || state.muted != prev.muted)
    last = millis();
  const bool dim = millis()-last >= 60000 && state.phase != volume::Phase::Fault;
  if (dim != dimmed) { brightness(dim ? 0x18 : 0x8c); dimmed = dim; }
  dial.show(state);
  prev = state;
}

void setup() {
  Serial.begin(115200);
  if (!linkBus.begin()) controller.stop(volume::Error::Pins);
  controller.memoryOK = memory.begin("v2-volume",false);
  controller.start(controller.memoryOK ? memory.getUChar("code",volume::firstStart) : volume::firstStart);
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
  if (xTaskCreatePinnedToCore(service,"v2-relays",6144,nullptr,4,nullptr,0) != pdPASS) {
    controller.stop(volume::Error::Task);
    publish();
  }
}

void loop() {
  if (Serial.available() && Serial.read() == '?') {
    const auto s = snapshot();
    Serial.printf("V2-VOL v1.1 state=%s code=%u target=%u mute=%u sync=%u sent=%u last_us=%u "
                  "known=%02X/%02X commanded=%u/%u err=%u memory=%u busy=%u\n",
        face::status(s),unsigned(s.level),unsigned(s.target()),unsigned(s.muted),s.syncCount,
        s.pulses,unsigned(s.duration),unsigned(s.ladder.known[0]),unsigned(s.ladder.known[1]),
        unsigned(s.ladder.code[0]),unsigned(s.ladder.code[1]),unsigned(s.error),unsigned(s.memoryOK),
        unsigned(s.busy()));
  }
  delay(10);
}
