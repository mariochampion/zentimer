#pragma once
#include <Arduino.h>

// Ask the computer on the USB cable for a file (answered by scripts/quotes_bridge.py).
//
// Protocol (lines end with \n):
//   board -> computer:  @@FILE?<name>
//   computer -> board:  @@FILE:<size>:<sum>   then <size> raw bytes in 256-byte chunks
//                  or:  @@FILE:ERR:<message>
//   board -> computer:  @@ACK   after each chunk is saved; the computer waits for it
//                               before sending the next chunk (flash writes stall the UART)
// <sum> is the sum of all bytes, mod 2^32.
namespace usb {
bool requestFile(const char* name, const char* destPath, size_t maxBytes, String& msg);
}
