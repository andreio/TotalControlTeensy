#pragma once

#include "types.h"
#include <Arduino.h>

// What the display says about a message: the names of its type, of its
// option and of a TAE function, and its summary on the preset page. Also the
// values a message starts with when its type is chosen, and those of a NAM
// message when its operation or its parameter changes.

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
// "PC 12", "CC 7=127", "LOOPS", "RACK 012 T", "TAE DELAY", "LOAD 012",
// "DELAY TOGGLE", "GAIN 6.2/8.0", "-" ..
void summarizeMessage(const Message *message, char *summary);

// A NAM message (nam_actions.h). Its option is its operation (NAM_OP):
// "LOAD", "PRESET -", .. "STEP".
const char *namOperationLabel(uint8_t op);
// BLOCK OFF, ON, TOGGLE; SET, TOGGLE, STEP.
bool isNamBlockOp(uint8_t op);
bool isNamParamOp(uint8_t op);
// Its parameter's index in the table (amplifire_params.h), -1 for none.
int16_t namMessageParam(const Message *message);
// Its parameter is now `index`: value A is the parameter's default, B starts
// from it as the operation wants.
void setNamMessageParam(Message *message, uint16_t index);
// Its operation changed: a parameter and values that go with it.
void fitNamMessage(Message *message);

// Texts of the parameter table. A block: "DELAY", its short name, or the
// pedal's 4 characters when that is longer than `size` holds. A parameter
// with its block: "DELAY WET LEVEL" (NAM_PARAM_TEXT_LENGTH characters when
// that will do). A value: `full`, as its pages show it ("6.2 dB",
// "TubeScreamer"); else short, for a summary ("6.2", "TS"). A step, with its
// sign: "+1.0 dB", "+1".
const size_t NAM_PARAM_TEXT_LENGTH = 16;
void formatNamBlock(uint8_t block, char *text, size_t size);
void formatNamParam(uint16_t index, char *text, size_t size);
void formatNamValue(uint16_t index, int16_t raw, bool full, char *text,
                    size_t size);
void formatNamStep(uint16_t index, int16_t step, bool full, char *text,
                   size_t size);
