#pragma once

// The FRAM for the simulator: the calls of Adafruit FRAM SPI 2.6 that the
// firmware uses, on a byte array (hw/sim_hw.h).

#include <Arduino.h>

class Adafruit_FRAM_SPI {
public:
  explicit Adafruit_FRAM_SPI(int8_t cs) { (void)cs; }
  bool begin(uint8_t addressSizeBytes = 2);
  bool writeEnable(bool enable);
  bool write8(uint32_t address, uint8_t value);
  bool write(uint32_t address, const uint8_t *values, size_t count);
  uint8_t read8(uint32_t address);
  bool read(uint32_t address, uint8_t *values, size_t count);
};
