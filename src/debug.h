#pragma once

#include <Arduino.h>

// Debug output on Serial, only while a terminal holds the port (DTR set, as
// `pio device monitor` does), so nothing is queued while nobody listens.
#define DEBUG_PRINTF(...)                                                      \
  do {                                                                         \
    if (Serial.dtr())                                                          \
      Serial.printf(__VA_ARGS__);                                              \
  } while (0)

#define DEBUG_PRINTLN(...)                                                     \
  do {                                                                         \
    if (Serial.dtr())                                                          \
      Serial.println(__VA_ARGS__);                                             \
  } while (0)
