#pragma once
#include <Arduino.h>

// XPT2046 resistive touch, read with bit-banged SPI on its own pins (CLK 25, MOSI 32, MISO 39,
// CS 33, IRQ 36). Bit-banging frees the ESP32's VSPI controller for the microSD card, which
// sits on VSPI's pins (18/19/23/5). The sampling, averaging and rotation-1 maths are ported
// unchanged from PaulStoffregen/XPT2046_Touchscreen v1.4, so raw coordinates (and the
// TOUCH_*_MIN/MAX calibration in config.h) match what the library produced.
namespace touch {
void begin();
// true while pressed; rawX/rawY are 0..4095 in landscape (the library's rotation 1)
bool read(int16_t& rawX, int16_t& rawY);
}  // namespace touch
