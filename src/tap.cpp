#include "tap.h"
#include "nextion_main.h"
#include <Arduino.h>

double lastTapMs = 0;
int tapValue = 1000;
bool tapSent = false;
int tapTimeoutMs = 2000;

void updateTap() {
  tapSent = false;
  double ms = millis();
  if (lastTapMs) {
    tapValue = (tapValue + (ms - lastTapMs)) / 2;
  }
  lastTapMs = ms;
  Serial.printf("Tapping...%d", tapValue);
}

void processTap() {
  double ms = millis();
  double diff = ms - lastTapMs;
  if (diff > tapTimeoutMs) {
    lastTapMs = 0;
    return;
  }
  if (!tapSent) {
    sendTap();
    tapSent = true;
  };
}

void sendTap() {
  NEXTION_PRINT("pInf2.txt=\"%d\"", tapValue);
  NEXTION_PRINT("tap_timer.tim=%d", tapValue);
}
