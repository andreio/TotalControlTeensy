#pragma once

#include <Arduino.h>

// Debug output on Serial, only while a terminal holds the port (DTR set, as
// `pio device monitor` does). Serial is also the Nextion pass-through port:
// Nextion Editor opens it with DTR off, and text queued while nobody listens
// would otherwise reach the editor ahead of the display's replies.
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
