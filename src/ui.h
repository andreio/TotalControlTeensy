#pragma once

#include "types.h"
#include <Arduino.h>

extern PseudoBank currentBank;
extern uint8_t nextionPage;

void selectBank(uint8_t index);
void updateUI();
void setNextionPageRolled(uint8_t page);
void setNextionPageAbsolute(uint8_t page);
void updateNextionBlink(uint8_t index);
void updateNextionBlinks();
