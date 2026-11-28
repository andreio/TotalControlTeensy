#pragma once

#include <Adafruit_FRAM_SPI.h>
#include <Arduino.h>

// MEMORY LOCATIONS
const uint32_t CONTROLLER_PRESETS_ADDRESS = 1000;
const uint32_t RACK_PRESETS_ADDRESS = 50000;
const uint32_t CONTROLLER_BANK_NAMES_ADDRESS = 60000;
const uint32_t RACK_BANK_NAMES_ADDRESS = 62000;
const uint32_t RACK_LOOP_NAMES_ADDRESS = 64000;

extern Adafruit_FRAM_SPI fram;
