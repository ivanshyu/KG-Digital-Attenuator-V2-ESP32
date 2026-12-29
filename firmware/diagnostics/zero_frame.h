#pragma once

// Detached scope fixture only. The DIN marker ends before selection.
// No data argument: a selected clock can only sample zero.
namespace zero_frame {
constexpr int clockPin = 40, dataPin = 39, selectPin = 44;

template <typename Bus>
void send(Bus &bus) {
  bus.write(dataPin, true);
  bus.waitUs(60);
  bus.write(dataPin, false);
  bus.waitUs(40);
  bus.write(selectPin, false);
  bus.waitUs(10);
  for (int group = 0; group < 4; ++group) {
    if (group) bus.waitUs(25);
    for (int bit = 0; bit < 8; ++bit) {
      bus.write(clockPin, true);
      bus.waitUs(5);
      bus.write(clockPin, false);
      bus.waitUs(5);
    }
  }
  bus.waitUs(10);
  bus.write(selectPin, true);
}
}
