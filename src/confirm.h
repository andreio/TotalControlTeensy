#pragma once

#include <Arduino.h>

// The confirm page: a question before anything destructive. The firmware
// opens it, fills it when it reports, and after the answer sends the display
// to returnPage (unless the action showed another page).
typedef void (*ConfirmAction)();

// Without onYes the page offers only Cancel. Either action may be nullptr.
void askConfirm(const char *title, const char *detail, ConfirmAction onYes,
                ConfirmAction onCancel, uint8_t returnPage);
// The page went away without an answer.
void closeConfirm();
void showConfirmPage();
void onConfirmTouch(uint8_t id, bool pressed);
