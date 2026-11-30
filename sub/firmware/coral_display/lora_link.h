#pragma once
#include <Arduino.h>

// Repeats what the OLED shows over an Ebyte E32 (LoRa 433 MHz, transparent mode) to a
// distant receiver (another E32 on a USB-serial adapter).
namespace LoraLink {
// Call once from setup(), before CoralDisplay::begin(). false means the radio task did
// not start; the display keeps working without it.
bool begin();

// Thread-safe. Submit the visible page as newline-separated ASCII lines. The task
// sends the latest page when AUX is ready, spacing screen starts by at least 1 s.
void setScreen(const char *lines);
}
