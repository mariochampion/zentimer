#pragma once
#include <Arduino.h>

// Length of one "minute". Override with -DMINUTE_MS=1000UL for fast testing (env:cyd-fast).
#ifndef MINUTE_MS
#define MINUTE_MS 60000UL
#endif

// Session lengths in minutes
static const uint8_t FOCUS_MINUTES[] = {15, 25, 45};
static const uint8_t BREAK_MINUTES[] = {5, 15};

// Pins
#define PIN_SPEAKER 26  // onboard "SPEAK" connector amp input; driven by the built-in DAC (I2S0) in sound.cpp
#define PIN_LED_R 4     // RGB LED on the back, active LOW
#define PIN_LED_G 16
#define PIN_LED_B 17

// microSD slot (on the VSPI controller; touch is bit-banged to leave VSPI free)
#define SD_CS   5
#define SD_SCK  18
#define SD_MISO 19
#define SD_MOSI 23
#define SD_SPI_HZ 10000000  // 10 MHz: plenty for WAV streaming, tolerant of cheap cards
#define CHIMES_DIR "/chimes"

#define XPT2046_IRQ  36
#define XPT2046_MOSI 32
#define XPT2046_MISO 39
#define XPT2046_CLK  25
#define XPT2046_CS   33

// Rough raw touch -> screen mapping (landscape). Refine with calibration later.
#define TOUCH_X_MIN 200
#define TOUCH_X_MAX 3700
#define TOUCH_Y_MIN 240
#define TOUCH_Y_MAX 3800

// Largest quotes file accepted from the URL (LittleFS has ~900KB in total)
#define QUOTES_MAX_DOWNLOAD (128 * 1024)
