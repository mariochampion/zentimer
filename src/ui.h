#pragma once
#include <Arduino.h>
#include <TFT_eSPI.h>
#include "session_timer.h"

// Screen is 320x240 in landscape. Look and layout follow the Claude Design canvas
// (see CLAUDE.md, "Design canvas").
struct Button {
  int16_t x, y, w, h;
  String label;  // main text
  String sub;    // smaller text: under the label on tall buttons, beside it on short ones
  uint16_t color;      // fill
  uint8_t font;        // TFT_eSPI font number for the label (2 small, 4 large)
  uint16_t textColor;  // white = selected / pressed; dark green-grey = unselected
};

namespace ui {
// Palette (RGB565), from the design
extern const uint16_t GOLD;       // #E7B718 titles, labels, Start, focus countdown
extern const uint16_t GREEN;      // #38D875 focus-length buttons, status lines
extern const uint16_t SAGE;       // #7BAF97 break buttons, bars, most buttons, selected rows
extern const uint16_t TEXT_DARK;  // #192E25 text on action buttons
extern const uint16_t TEXT_DIM;   // #3D5248 text on unselected options
extern const uint16_t NEUTRAL;    // #404040 unselected rows in Settings sub-screens
extern const uint16_t LIGHT;      // #C0C0C0 secondary text, bar outline
extern const uint16_t BT_BLUE;    // #2864E0 "BT" connected marker

Button button(int16_t x, int16_t y, int16_t w, int16_t h, const String& label, uint16_t fill,
              uint16_t textColor = TFT_WHITE, uint8_t font = 4, const String& sub = "");

void begin();
TFT_eSPI& tft();

void drawButton(const Button& b);
bool hit(const Button& b, int16_t x, int16_t y);
void flash(Button b);  // brief white-text "pressed" feedback, then redraw as it was

// Menu: the FOCUS / BREAK labels (buttons are drawn by the caller)
void drawMenuLabels();

// Focus timer as golden-ratio blocks that fill gold in a clockwise spiral, ending on the centre
// block, which shows the session length (design: "Focus blocks" row on the canvas).
//   Perimeter15: 14 edge tiles + one big centre block = 15 (15 min, 1 min/block; also the 30 s test).
//   Grid5: 5x5 = 25 blocks (25 min, 1 min/block).  Grid3: 3x3 = 9 blocks (45 min, 5 min/block).
enum class FocusLayout { Perimeter15, Grid5, Grid3 };
void setFocusLayout(FocusLayout layout, const String& centreLabel);  // call before drawSession()

// Session screen: label, empty blocks (focus) and buttons. Progress drawn by drawCountdown().
void drawSession(Mode mode, const Button& backBtn, const Button& pauseBtn);
void drawCountdown(uint32_t remainingMs, uint32_t totalMs, Mode mode, bool paused);

// Break quote, auto-fitted (26px, then 18px, then 16px). Pages only if even 16px won't fit.
size_t quotePages(const String& quote);
void drawQuotePage(const String& quote, size_t page);

// Focus done: "Good Joy!" heading (break buttons drawn by the caller) + "starting in N seconds"
void drawDone();
void drawDoneCountdown(int seconds);

// Settings-style screen: gold title, status (may contain one '\n'), rows, hint, bottom buttons
void drawPanel(const String& title, const String& status, uint16_t statusColor,
               const Button* rows, size_t nRows, const String& hint,
               const Button* bottom, size_t nBottom);

// Volume control (Speaker screen, always shown, just above the bottom buttons): "VOLUME" label +
// "-" [track] "+". The track is tappable and draggable; levels are 0..maxLevel. It sets the chime
// volume for whichever speaker plays: Bluetooth if connected, else the onboard one.
Button volumeMinusBtn();
Button volumePlusBtn();
bool volumeTrackHit(int16_t x, int16_t y);
uint8_t volumeLevelAt(int16_t x, uint8_t maxLevel);
void drawVolume(uint8_t level, uint8_t maxLevel);  // redraws just the control row
void drawSpeakerHint(const String& hint);

// Chimes picker: "<" and ">" buttons either side of a card with the chime's name, length,
// position ("2 of 6") and a green "current chime" line when it's the one in use.
Button chimePrevBtn();
Button chimeNextBtn();
bool chimeCardHit(int16_t x, int16_t y);
void drawChimeCard(const String& name, const String& length, size_t index, size_t count, bool current);
void drawChimeMessage(const String& message);  // e.g. no card / no chimes  // wrapped hint between the status line and the volume control

// Full-screen "please wait" message for blocking work (Wi-Fi, downloads)
void drawBusy(const String& title, const String& detail);

// Small "BT" marker on the menu, blue while a speaker is connected
void drawBtIndicator(bool connected);
}  // namespace ui
