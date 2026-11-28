#pragma once
#include <Arduino.h>

// Full-screen on-screen keyboard (320x240): text field + Cancel on top,
// 4 rows x 10 keys, and a bottom row [caps][symbols][space][del][OK].
namespace kb {

enum class Result { None, Ok, Cancel };

// masked: show '*' for all but the last typed character (passwords)
void open(const String& title, const String& initial, bool masked, size_t maxLen);
Result tap(int16_t x, int16_t y);
const String& text();

}  // namespace kb
