#pragma once

#include <Arduino.h>

const uint8_t CC_RACK_PING = 8;
const uint8_t CC_RACK_RECEIVE_1 = 23;
const uint8_t CC_RACK_RECEIVE_2 = 24;
const uint8_t CC_RACK_CHANNEL = 15;

void updateRackState(uint8_t index, bool triggered);
void toggleRackState(uint8_t index);
void sendRackUpdate();
