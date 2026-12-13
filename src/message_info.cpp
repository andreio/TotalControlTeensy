#include "message_info.h"
#include "amplifire_params.h"
#include "nam_actions.h"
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
  case NAM_TYPE:
    return "NAMPLIFIRE";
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
  case NAM_TYPE:
    return NAM_OP_COUNT;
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

// A NAM message's parameter and values follow its operation.
void setMessageOption(Message *message, uint8_t option) {
  if (message->type == TCPC) {
    message->omni = option ? RACK_OPTION_TOGGLE : RACK_OPTION_APPLY;
  } else {
    message->omni = option;
  }
  if (message->type == NAM_TYPE) {
    fitNamMessage(message);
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
  case NAM_TYPE:
    return namOperationLabel(option);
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
  // Its loops are its parameter and values: they start at 0 too. It loads
  // preset 1.
  case NAM_TYPE:
    namClearMessage(*message, NAM_LOAD);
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

// NAM messages

const char *namOperationLabel(uint8_t op) {
  static const char *const LABELS[NAM_OP_COUNT] = {
      "LOAD", "PRESET -", "PRESET +", "BLOCK OFF", "BLOCK ON",
      "BLOCK TGL", "SET", "TOGGLE", "STEP"};
  return op < NAM_OP_COUNT ? LABELS[op] : "?";
}

bool isNamBlockOp(uint8_t op) {
  return op == NAM_BLOCK_OFF || op == NAM_BLOCK_ON || op == NAM_BLOCK_TOGGLE;
}

bool isNamParamOp(uint8_t op) {
  return op == NAM_PARAM_SET || op == NAM_PARAM_TOGGLE ||
         op == NAM_PARAM_STEP;
}

int16_t namMessageParam(const Message *message) {
  return namParamIndex(namParamId(*message));
}

static void upperCase(char *text) {
  for (; *text; text++) {
    if (*text >= 'a' && *text <= 'z') {
      *text -= 'a' - 'A';
    }
  }
}

// The table's short name when it fits, else the pedal's own (4 characters).
void formatNamBlock(uint8_t block, char *text, size_t size) {
  const afp::Block &b = afp::kBlocks[block];
  strlcpy(text, strlen(b.shortName) < size ? b.shortName : b.lcd, size);
  upperCase(text);
}

void formatNamParam(uint16_t index, char *text, size_t size) {
  const afp::Param &p = afp::kParams[index];
  const afp::Block &b = afp::kBlocks[afp::kBlocks[p.block].of];
  const char *block = strlen(b.shortName) + strlen(p.shortName) < NAM_PARAM_TEXT_LENGTH ? b.shortName : b.lcd;
  snprintf(text, size, "%s %s", block, p.shortName);
  upperCase(text);
}

// raw x step with the parameter's digits, as its pages show it: "-24.5".
static void formatNamNumber(const afp::Param &p, int16_t raw, bool unit,
                            char *text, size_t size) {
  const uint8_t digits = p.decimals < 4 ? p.decimals : 4;
  long scale = 1;
  for (uint8_t i = 0; i < digits; i++) {
    scale *= 10;
  }
  const float exact = raw * p.step * scale;
  const long scaled = (long)(exact < 0 ? exact - 0.5f : exact + 0.5f);
  const unsigned long magnitude = scaled < 0 ? -scaled : scaled;
  char number[24];
  if (digits) {
    snprintf(number, sizeof(number), "%s%lu.%0*lu", scaled < 0 ? "-" : "",
             magnitude / scale, (int)digits, magnitude % scale);
  } else {
    snprintf(number, sizeof(number), "%ld", scaled);
  }
  if (unit && p.unit[0]) {
    snprintf(text, size, "%s %s", number, p.unit);
  } else {
    strlcpy(text, number, size);
  }
}

void formatNamValue(uint16_t index, int16_t raw, bool full, char *text,
                    size_t size) {
  const afp::Param &p = afp::kParams[index];
  switch (p.type) {
  case afp::Type::Switch:
    strlcpy(text, raw ? "ON" : "OFF", size);
    return;
  case afp::Type::Enum:
    if (raw < 0 || raw >= p.nvalues) {
      snprintf(text, size, "%d", raw);
    } else if (full || !p.valuesShort) {
      strlcpy(text, p.values[raw], size);
    } else {
      strlcpy(text, p.valuesShort[raw], size);
    }
    if (!full) {
      upperCase(text);
    }
    return;
  case afp::Type::Ref:
    snprintf(text, size, "%d", raw);
    return;
  case afp::Type::Value:
    break;
  }
  formatNamNumber(p, raw, full, text, size);
}

void formatNamStep(uint16_t index, int16_t step, bool full, char *text,
                   size_t size) {
  const afp::Param &p = afp::kParams[index];
  if (p.type != afp::Type::Value) {
    snprintf(text, size, "%+d", step);
    return;
  }
  char number[24];
  formatNamNumber(p, step, full, number, sizeof(number));
  snprintf(text, size, "%s%s", step > 0 ? "+" : "", number);
}

// What the second value starts as: the other end of the range for a toggle
// (the other item of an enumeration), a twentieth of the range for a step.
static int16_t namStartB(const afp::Param &p, uint8_t op, int16_t a) {
  if (op == NAM_PARAM_TOGGLE) {
    if (p.type == afp::Type::Value) {
      return a == p.max ? p.min : p.max;
    }
    return a == p.min && p.min < p.max ? p.min + 1 : p.min;
  }
  if (op == NAM_PARAM_STEP && p.type == afp::Type::Value) {
    const int16_t step = (p.max - p.min) / 20;
    return step < 1 ? 1 : step;
  }
  return op == NAM_PARAM_STEP ? 1 : 0;
}

void setNamMessageParam(Message *message, uint16_t index) {
  const afp::Param &p = afp::kParams[index];
  namSetParamId(*message, p.id16);
  namSetValueA(*message, p.def);
  namSetValueB(*message, namStartB(p, message->omni, p.def));
}

// A block's operation names the block by its on switch: the first block
// that has one when the parameter is none. A parameter's operation keeps
// value A when it is in the range and starts B again.
void fitNamMessage(Message *message) {
  int16_t index = namMessageParam(message);
  if (isNamBlockOp(message->omni)) {
    if (index < 0 || namBlockOf(index) < 0) {
      int16_t on = index < 0 ? -1
                             : namOnParam(afp::kBlocks[afp::kParams[index].block].of);
      for (uint8_t b = 0; on < 0 && b < afp::kBlockCount; b++) {
        on = namOnParam(b);
      }
      namSetParamId(*message, namIdOf(on));
    }
    namSetValueA(*message, 0);
    namSetValueB(*message, 0);
  } else if (isNamParamOp(message->omni)) {
    if (index < 0) {
      setNamMessageParam(message, 0);
      return;
    }
    const afp::Param &p = afp::kParams[index];
    int16_t a = namValueA(*message);
    if (a < p.min || a > p.max) {
      a = p.def;
      namSetValueA(*message, a);
    }
    namSetValueB(*message, namStartB(p, message->omni, a));
  }
}

// "NAME VALUES", cut to the summary's size.
static void joinSummary(char *summary, const char *first, const char *second) {
  strlcpy(summary, first, MESSAGE_SUMMARY_SIZE);
  strlcat(summary, " ", MESSAGE_SUMMARY_SIZE);
  strlcat(summary, second, MESSAGE_SUMMARY_SIZE);
}

// "LOAD 012", "NAM PRESET +", "DELAY TOGGLE", "GAIN 6.2/8.0", "GAIN +1".
// The parameter has its short name when that fits beside the values, else
// the pedal's own, cut as needed.
static void summarizeNam(const Message *message, char *summary) {
  static const char *const BLOCK_STATES[] = {"OFF", "ON", "TOGGLE"};
  const uint8_t op = message->omni;
  const int16_t index = namMessageParam(message);
  char name[MESSAGE_SUMMARY_SIZE];
  char values[MESSAGE_SUMMARY_SIZE];
  if (op == NAM_LOAD) {
    snprintf(summary, MESSAGE_SUMMARY_SIZE, "LOAD %03d", message->pcNumber + 1);
    return;
  }
  if (op == NAM_PRESET_DOWN || op == NAM_PRESET_UP) {
    snprintf(summary, MESSAGE_SUMMARY_SIZE, "NAM PRESET %c",
             op == NAM_PRESET_UP ? '+' : '-');
    return;
  }
  if (index < 0 || op >= NAM_OP_COUNT) {
    strlcpy(summary, "NAM ?", MESSAGE_SUMMARY_SIZE);
    return;
  }
  if (isNamBlockOp(op)) {
    const char *state = BLOCK_STATES[op - NAM_BLOCK_OFF];
    const int16_t block = namBlockOf(index);
    formatNamBlock(block >= 0 ? block : afp::kParams[index].block, name,
                   MESSAGE_SUMMARY_SIZE - 1 - strlen(state));
    joinSummary(summary, name, state);
    return;
  }
  if (op == NAM_PARAM_STEP) {
    formatNamStep(index, namValueB(*message), false, values, sizeof(values));
  } else {
    formatNamValue(index, namValueA(*message), false, values, sizeof(values));
    const size_t used = strlen(values);
    if (op == NAM_PARAM_TOGGLE && used + 2 < sizeof(values)) {
      values[used] = '/';
      formatNamValue(index, namValueB(*message), false, values + used + 1,
                     sizeof(values) - used - 1);
    }
  }
  // The name, a space and the values in 12 characters.
  const afp::Param &p = afp::kParams[index];
  const int room = (int)MESSAGE_SUMMARY_SIZE - 2 - (int)strlen(values);
  if (room < 1) {
    strlcpy(summary, values, MESSAGE_SUMMARY_SIZE);
    return;
  }
  strlcpy(name, strlen(p.shortName) <= (size_t)room ? p.shortName : p.lcd,
          room + 1);
  upperCase(name);
  joinSummary(summary, name, values);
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
  // "VIEW LOOPS", and "VIEW 1" for a user view, "NAMPLIFIRE" for its view.
  case MODE_TYPE:
    if (isViewMode(message->omni) || message->omni == NAM_MODE) {
      strlcpy(summary, messageOptionLabel(message), MESSAGE_SUMMARY_SIZE);
    } else {
      snprintf(summary, MESSAGE_SUMMARY_SIZE, "VIEW %s",
               messageOptionLabel(message));
    }
    return;
  case NAM_TYPE:
    summarizeNam(message, summary);
    return;
  case NONE_TYPE:
    strlcpy(summary, "-", MESSAGE_SUMMARY_SIZE);
    return;
  }
  // A type this firmware doesn't know.
  strlcpy(summary, "?", MESSAGE_SUMMARY_SIZE);
}
