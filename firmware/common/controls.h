#pragma once
#include <stdint.h>

// GPIO6 is bit 1 and GPIO5 is bit 0. Facing this MD50ET, CW is 3->2->0->1->3.
// Count a full quadrature cycle. Contact bounce cancels on retracing an edge.
class Encoder {
 public:
  explicit Encoder(uint8_t ab) : last(ab) {}

  int update(uint8_t ab) {
    static constexpr int8_t edges[16] = {
       0, -1,  1,  0,
       1,  0,  0, -1,
      -1,  0,  0,  1,
       0,  1, -1,  0
    };
    if ((last ^ ab) == 3) {
      ++invalid;
      partial = 0;  // Missed edge, direction unknown
    }
    partial += edges[(last << 2) | ab];
    last = ab;
    if (partial > -4 && partial < 4) return 0;
    int step = -partial / 4;
    partial = 0;
    return step;
  }

  unsigned invalid = 0;

 private:
  uint8_t last;
  int partial = 0;
};

class Button {
 public:
  bool down = false;

  bool changed(bool pressed, uint32_t now) {
    if (raw != pressed) {
      raw = pressed;
      since = now;
    }
    if (down == raw || now - since < 30) return false;
    down = raw;
    return true;
  }

 private:
  bool raw = false;
  uint32_t since = 0;
};

struct Rotation {
  int level = 128;
  unsigned cw = 0, ccw = 0;
  int direction = 0;

  void turn(int step) {
    if (!step) return;
    direction = step;
    if (step > 0) {
      ++cw;
      if (level < 255) ++level;
    } else if (step < 0) {
      ++ccw;
      if (level > 0) --level;
    }
  }

};

struct TestState : Rotation {
  unsigned presses = 0, touches = 0;
  bool complete() const { return cw && ccw && presses && touches; }
};
