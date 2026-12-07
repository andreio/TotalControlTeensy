#include "message_info.h"
#include "perf_pages.h"
#include "ui.h"

const uint8_t NOTE_DEFAULT_VELOCITY = 100;
const uint8_t DELAY_DEFAULT = 25; // 250 ms
const uint8_t SCROLL_DEFAULT_HIGH = 127;
const uint8_t SCROLL_DEFAULT_STEP = 1;

const char *messageTypeLabel(MSG_TYPE type) {
  switch (type) {
  case NONE_TYPE:
    return "NONE";
  case PC:
    return "PC";
  case CC:
    return "CC";
  case TCCC:
    return "LOOPS";
  case TCPC:
    return "RACK";
  case NOTE_TYPE:
    return "NOTE";
  case REALTIME_TYPE:
    return "START-STOP";
  case DELAY_TYPE:
    return "DELAY";
  case BANK_TYPE:
    return "BANK";
  case PRESET_TYPE:
    return "PRESET";
  case PC_SCROLL_TYPE:
    return "PC SCROLL";
  case CC_SCROLL_TYPE:
    return "CC SCROLL";
  case TAE_TYPE:
    return "TAE";
  // What the footswitches do is a view to the player.
  case MODE_TYPE:
    return "VIEW";
  }
  return "?";
}

const char *taeFunctionLabel(uint8_t function) {
  switch (function) {
  case TAE_FUNCTION_RIG:
    return "RIG";
  case TAE_FUNCTION_FX_LOOP:
    return "LOOP";
  case TAE_FUNCTION_AMP_CTL:
    return "AMP CTL";
  case TAE_FUNCTION_COMP:
    return "COMP";
  case TAE_FUNCTION_DELAY:
    return "DELAY";
  case TAE_FUNCTION_REVERB:
    return "REVERB";
  case TAE_FUNCTION_SP_EQ:
    return "SP EQ";
  case TAE_FUNCTION_LINE_EQ:
    return "LINE EQ";
  }
  return "?";
}

bool messageUsesChannel(MSG_TYPE type) {
  return type == PC || type == CC || type == NOTE_TYPE ||
         type == PC_SCROLL_TYPE || type == CC_SCROLL_TYPE;
}

uint8_t messageOptionCount(const Message *message) {
  if (message->action == TAP) {
    return 0;
  }
  switch (message->type) {
  case PC:
  case TCPC:
  case NOTE_TYPE:
  case PRESET_TYPE:
  case PC_SCROLL_TYPE:
  case CC_SCROLL_TYPE:
    return 2;
  case REALTIME_TYPE:
  case BANK_TYPE:
    return 3;
  case MODE_TYPE:
    return FOOTSWITCH_MODE_COUNT;
  case TAE_TYPE:
    return message->ccNumber == TAE_FUNCTION_RIG ? 0 : 3;
  case CC:
  case TCCC:
  case DELAY_TYPE:
  case NONE_TYPE:
    break;
  }
  return 0;
}

// A Rack message toggles only with omni 2: an older editor may have left it
// a PC message's 1. For a PC message any omni but 0 is "all channels".
uint8_t messageOption(const Message *message) {
  switch (message->type) {
  case TCPC:
    return message->omni == RACK_OPTION_TOGGLE ? 1 : 0;
  case PC:
    return message->omni ? 1 : 0;
  default:
    break;
  }
  return message->omni;
}

void setMessageOption(Message *message, uint8_t option) {
  if (message->type == TCPC) {
    message->omni = option ? RACK_OPTION_TOGGLE : RACK_OPTION_APPLY;
  } else {
    message->omni = option;
  }
}

const char *messageOptionLabel(const Message *message) {
  static const char *const RACK_OPTIONS[] = {"APPLY", "TOGGLE"};
  static const char *const NOTE_OPTIONS[] = {"NOTE ON", "NOTE OFF"};
  static const char *const REALTIME_OPTIONS[] = {"START", "STOP", "CONTINUE"};
  static const char *const BANK_OPTIONS[] = {"UP", "DOWN", "JUMP"};
  static const char *const PRESET_OPTIONS[] = {"ENGAGE", "TOGGLE"};
  static const char *const SCROLL_OPTIONS[] = {"UP", "DOWN"};
  static const char *const TAE_OPTIONS[] = {"OFF", "ON", "TOGGLE"};
  uint8_t option = messageOption(message);
  if (option >= messageOptionCount(message)) {
    return "?";
  }
  switch (message->type) {
  case PC:
    return "ALL CH";
  case TCPC:
    return RACK_OPTIONS[option];
  case NOTE_TYPE:
    return NOTE_OPTIONS[option];
  case REALTIME_TYPE:
    return REALTIME_OPTIONS[option];
  case BANK_TYPE:
    return BANK_OPTIONS[option];
  case PRESET_TYPE:
    return PRESET_OPTIONS[option];
  case PC_SCROLL_TYPE:
  case CC_SCROLL_TYPE:
    return SCROLL_OPTIONS[option];
  case TAE_TYPE:
    return TAE_OPTIONS[option];
  case MODE_TYPE:
    return footswitchModeLabel(option);
  case CC:
  case TCCC:
  case DELAY_TYPE:
  case NONE_TYPE:
    break;
  }
  return "?";
}

void setMessageType(Message *message, MSG_TYPE type) {
  message->type = type;
  message->ccNumber = 0;
  message->pcNumber = 0;
  message->ccValue = 0;
  message->omni = 0;
  message->rackPreset = 0;
  if (!messageUsesChannel(type)) {
    message->midiChannel = 0;
  }
  switch (type) {
  case NOTE_TYPE:
    message->ccValue = NOTE_DEFAULT_VELOCITY;
    break;
  case DELAY_TYPE:
    message->ccValue = DELAY_DEFAULT;
    break;
  // From 0 to 127, the CC in steps of 1.
  case PC_SCROLL_TYPE:
    message->rackPreset = SCROLL_DEFAULT_HIGH;
    break;
  case CC_SCROLL_TYPE:
    message->rackPreset = SCROLL_DEFAULT_HIGH;
    message->ccValue = SCROLL_DEFAULT_STEP;
    break;
  // The TAE's delay, toggled; rig 1 once the function is RIG.
  case TAE_TYPE:
    message->ccNumber = TAE_FUNCTION_DELAY;
    message->omni = TAE_STATE_TOGGLE;
    message->ccValue = 1;
    break;
  case NONE_TYPE:
  case PC:
  case CC:
  case TCCC:
  case TCPC:
  case REALTIME_TYPE:
  case BANK_TYPE:
  case PRESET_TYPE:
  case MODE_TYPE:
    break;
  }
}

static void summarizeBank(const Message *message, char *summary) {
  switch (message->omni) {
  case BANK_OPTION_UP:
    strlcpy(summary, "BANK +", MESSAGE_SUMMARY_SIZE);
    break;
  case BANK_OPTION_DOWN:
    strlcpy(summary, "BANK -", MESSAGE_SUMMARY_SIZE);
    break;
  default:
    snprintf(summary, MESSAGE_SUMMARY_SIZE, "BANK %02d", message->ccValue);
    break;
  }
}

static void summarizeTae(const Message *message, char *summary) {
  if (message->ccNumber == TAE_FUNCTION_RIG) {
    snprintf(summary, MESSAGE_SUMMARY_SIZE, "TAE RIG %d", message->ccValue);
  } else {
    snprintf(summary, MESSAGE_SUMMARY_SIZE, "TAE %s",
             taeFunctionLabel(message->ccNumber));
  }
}

void summarizeMessage(const Message *message, char *summary) {
  if (message->action == TAP) {
    strlcpy(summary, "TAP", MESSAGE_SUMMARY_SIZE);
    return;
  }
  char label[PRESET_LABEL_SIZE];
  bool second = messageOption(message) == 1;
  switch (message->type) {
  case PC:
    snprintf(summary, MESSAGE_SUMMARY_SIZE, "PC %d", message->pcNumber);
    return;
  case CC:
    snprintf(summary, MESSAGE_SUMMARY_SIZE, "CC %d=%d", message->ccNumber,
             message->ccValue);
    return;
  case TCCC:
    strlcpy(summary, "LOOPS", MESSAGE_SUMMARY_SIZE);
    return;
  case TCPC:
    if (second) {
      snprintf(summary, MESSAGE_SUMMARY_SIZE, "RACK %03d T",
               message->rackPreset);
    } else {
      snprintf(summary, MESSAGE_SUMMARY_SIZE, "RACK %03d", message->rackPreset);
    }
    return;
  case NOTE_TYPE:
    snprintf(summary, MESSAGE_SUMMARY_SIZE, second ? "NOTE OFF %d" : "NOTE %d",
             message->ccNumber);
    return;
  // The option says it all: START, STOP, CONTINUE.
  case REALTIME_TYPE:
    strlcpy(summary, messageOptionLabel(message), MESSAGE_SUMMARY_SIZE);
    return;
  case DELAY_TYPE:
    snprintf(summary, MESSAGE_SUMMARY_SIZE, "DELAY %dms",
             message->ccValue * 10);
    return;
  case BANK_TYPE:
    summarizeBank(message, summary);
    return;
  case PRESET_TYPE:
    presetLabel(message->rackPreset, label);
    snprintf(summary, MESSAGE_SUMMARY_SIZE, "%s %s", second ? "TGL" : "ENG",
             label);
    return;
  case PC_SCROLL_TYPE:
    snprintf(summary, MESSAGE_SUMMARY_SIZE, "PC SCR %c", second ? '-' : '+');
    return;
  case CC_SCROLL_TYPE:
    snprintf(summary, MESSAGE_SUMMARY_SIZE, "CC%d SCR %c", message->ccNumber,
             second ? '-' : '+');
    return;
  case TAE_TYPE:
    summarizeTae(message, summary);
    return;
  // "VIEW LOOPS", and "VIEW 1" for a user view.
  case MODE_TYPE:
    if (isViewMode(message->omni)) {
      strlcpy(summary, messageOptionLabel(message), MESSAGE_SUMMARY_SIZE);
    } else {
      snprintf(summary, MESSAGE_SUMMARY_SIZE, "VIEW %s",
               messageOptionLabel(message));
    }
    return;
  case NONE_TYPE:
    strlcpy(summary, "-", MESSAGE_SUMMARY_SIZE);
    return;
  }
  // A type this firmware doesn't know.
  strlcpy(summary, "?", MESSAGE_SUMMARY_SIZE);
}
