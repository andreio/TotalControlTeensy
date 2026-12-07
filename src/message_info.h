#pragma once

#include "types.h"
#include <Arduino.h>

// What the display says about a message: the names of its type, of its
// option and of a TAE function, and its summary on the preset page. Also the
// values a message starts with when its type is chosen.

const size_t MESSAGE_SUMMARY_SIZE = 13; // msg0-msg7 hold 12 characters

// The type's name, as the types page draws it.
const char *messageTypeLabel(MSG_TYPE type);
// "RIG", "LOOP", "AMP CTL", .. "LINE EQ".
const char *taeFunctionLabel(uint8_t function);
// The type has a MIDI channel.
bool messageUsesChannel(MSG_TYPE type);

// The option of a message is its omni byte. How many options it has; 0 when
// it has none (also a Tap message, and a TAE message that calls a rig).
uint8_t messageOptionCount(const Message *message);
// Which of them is chosen, from 0; and its name.
uint8_t messageOption(const Message *message);
void setMessageOption(Message *message, uint8_t option);
const char *messageOptionLabel(const Message *message);

// Changes the type. Its fields get the type's defaults; the action, the loops
// and, if the type has one, the channel stay.
void setMessageType(Message *message, MSG_TYPE type);
// "PC 12", "CC 7=127", "LOOPS", "RACK 012 T", "TAE DELAY", "-" ..
void summarizeMessage(const Message *message, char *summary);
