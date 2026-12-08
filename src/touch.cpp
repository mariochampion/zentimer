#include "touch.h"
#include "config.h"

namespace {
constexpr int Z_THRESHOLD = 400;     // pressure needed to count as a touch (library value)
constexpr int Z_THRESHOLD_INT = 75;  // below this, the panel is idle again
constexpr uint32_t MSEC_THRESHOLD = 3;

bool active = false;  // like the library's isrWake: keep sampling until the panel goes idle
uint32_t lastRead = 0;
int16_t lastX = 0, lastY = 0;
int lastZ = 0;

// SPI mode 0, MSB first: data out on the falling edge, sampled on the rising edge.
// digitalWrite-speed toggling runs at a few hundred kHz; the XPT2046 is fine with that.
uint16_t xfer(uint16_t out, uint8_t bits) {
  uint16_t in = 0;
  for (int i = bits - 1; i >= 0; i--) {
    digitalWrite(XPT2046_MOSI, (out >> i) & 1);
    delayMicroseconds(1);
    digitalWrite(XPT2046_CLK, HIGH);
    delayMicroseconds(1);
    in = (in << 1) | digitalRead(XPT2046_MISO);
    digitalWrite(XPT2046_CLK, LOW);
  }
  return in;
}
uint8_t transfer(uint8_t out) { return xfer(out, 8); }
uint16_t transfer16(uint16_t out) { return xfer(out, 16); }

int16_t besttwoavg(int16_t x, int16_t y, int16_t z) {
  int16_t da = abs(x - y), db = abs(x - z), dc = abs(z - y);
  if (da <= db && da <= dc) return (x + y) >> 1;
  if (db <= da && db <= dc) return (x + z) >> 1;
  return (y + z) >> 1;
}

// Port of XPT2046_Touchscreen::update()
void update() {
  if (!active && digitalRead(XPT2046_IRQ) == HIGH) return;  // IRQ goes low on touch
  active = true;
  uint32_t now = millis();
  if (now - lastRead < MSEC_THRESHOLD) return;

  int16_t data[6];
  digitalWrite(XPT2046_CS, LOW);
  transfer(0xB1 /* Z1 */);
  int16_t z1 = transfer16(0xC1 /* Z2 */) >> 3;
  int z = z1 + 4095;
  int16_t z2 = transfer16(0x91 /* X */) >> 3;
  z -= z2;
  if (z >= Z_THRESHOLD) {
    transfer16(0x91 /* X */);  // dummy X measure, 1st is always noisy
    data[0] = transfer16(0xD1 /* Y */) >> 3;
    data[1] = transfer16(0x91 /* X */) >> 3;  // make 3 x-y measurements
    data[2] = transfer16(0xD1 /* Y */) >> 3;
    data[3] = transfer16(0x91 /* X */) >> 3;
  } else {
    data[0] = data[1] = data[2] = data[3] = 0;
  }
  data[4] = transfer16(0xD0 /* Y */) >> 3;  // last Y, touch power down
  data[5] = transfer16(0) >> 3;
  digitalWrite(XPT2046_CS, HIGH);

  if (z < 0) z = 0;
  if (z < Z_THRESHOLD) {
    lastZ = 0;
    if (z < Z_THRESHOLD_INT) active = false;
    return;
  }
  lastZ = z;
  lastRead = now;
  // rotation 1: x and y as measured
  lastX = besttwoavg(data[0], data[2], data[4]);
  lastY = besttwoavg(data[1], data[3], data[5]);
}
}  // namespace

namespace touch {
void begin() {
  pinMode(XPT2046_CLK, OUTPUT);
  pinMode(XPT2046_MOSI, OUTPUT);
  pinMode(XPT2046_CS, OUTPUT);
  pinMode(XPT2046_MISO, INPUT);
  pinMode(XPT2046_IRQ, INPUT);
  digitalWrite(XPT2046_CS, HIGH);
  digitalWrite(XPT2046_CLK, LOW);
}

bool read(int16_t& rawX, int16_t& rawY) {
  update();
  if (lastZ < Z_THRESHOLD) return false;
  rawX = lastX;
  rawY = lastY;
  return true;
}
}  // namespace touch
