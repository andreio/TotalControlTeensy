#include "pedal.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <fstream>
#include <mach-o/dyld.h>
#include <unistd.h>

// Messages

static Message message(MSG_TYPE type, MSG_ACTION action) {
  Message result;
  result.type = type;
  result.action = action;
  return result;
}

Message pc(MSG_ACTION action, uint8_t channel, uint8_t program,
           bool allChannels) {
  Message result = message(PC, action);
  result.midiChannel = channel - 1;
  result.pcNumber = program;
  result.omni = allChannels;
  return result;
}

Message cc(MSG_ACTION action, uint8_t channel, uint8_t number, uint8_t value) {
  Message result = message(CC, action);
  result.midiChannel = channel - 1;
  result.ccNumber = number;
  result.ccValue = value;
  return result;
}

static LOOP_TOGGLE toggleOf(char c) {
  switch (c) {
  case '1':
    return SET;
  case '0':
    return UNSET;
  case 't':
    return TOGGLE;
  }
  return UNCHANGED;
}

Message loopsMsg(MSG_ACTION action, const char *loops) {
  Message result = message(TCCC, action);
  for (int i = 0; i < 9 && loops[i]; i++) {
    result.loops[i] = toggleOf(loops[i]);
  }
  return result;
}

Message rackMsg(MSG_ACTION action, uint8_t rackPreset, bool toggle) {
  Message result = message(TCPC, action);
  result.rackPreset = rackPreset;
  result.omni = toggle ? RACK_OPTION_TOGGLE : RACK_OPTION_APPLY;
  return result;
}

Message noteMsg(MSG_ACTION action, uint8_t channel, uint8_t note,
                uint8_t velocity, bool off) {
  Message result = message(NOTE_TYPE, action);
  result.midiChannel = channel - 1;
  result.ccNumber = note;
  result.ccValue = velocity;
  result.omni = off ? NOTE_OFF_OPTION : NOTE_ON_OPTION;
  return result;
}

Message realtimeMsg(MSG_ACTION action, uint8_t option) {
  Message result = message(REALTIME_TYPE, action);
  result.omni = option;
  return result;
}

Message delayMsg(MSG_ACTION action, uint8_t tensOfMs) {
  Message result = message(DELAY_TYPE, action);
  result.ccValue = tensOfMs;
  return result;
}

Message bankMsg(MSG_ACTION action, uint8_t option, uint8_t bank) {
  Message result = message(BANK_TYPE, action);
  result.omni = option;
  result.ccValue = bank;
  return result;
}

Message presetMsg(MSG_ACTION action, uint8_t target, bool toggle) {
  Message result = message(PRESET_TYPE, action);
  result.rackPreset = target;
  result.omni = toggle ? TOGGLE_PRESET : ENGAGE_PRESET;
  return result;
}

Message pcScroll(MSG_ACTION action, uint8_t channel, uint8_t low, uint8_t high,
                 bool down) {
  Message result = message(PC_SCROLL_TYPE, action);
  result.midiChannel = channel - 1;
  result.pcNumber = low;
  result.rackPreset = high;
  result.omni = down ? SCROLL_DOWN : SCROLL_UP;
  return result;
}

Message ccScroll(MSG_ACTION action, uint8_t channel, uint8_t number,
                 uint8_t low, uint8_t high, uint8_t step, bool down) {
  Message result = message(CC_SCROLL_TYPE, action);
  result.midiChannel = channel - 1;
  result.ccNumber = number;
  result.pcNumber = low;
  result.rackPreset = high;
  result.ccValue = step;
  result.omni = down ? SCROLL_DOWN : SCROLL_UP;
  return result;
}

Message taeMsg(MSG_ACTION action, uint8_t function, uint8_t stateOrRig) {
  Message result = message(TAE_TYPE, action);
  result.ccNumber = function;
  if (function == TAE_FUNCTION_RIG) {
    result.ccValue = stateOrRig;
  } else {
    result.omni = stateOrRig;
  }
  return result;
}

Message modeMsg(MSG_ACTION action, uint8_t mode) {
  Message result = message(MODE_TYPE, action);
  result.omni = mode;
  return result;
}

Message tapMsg(uint8_t channel, uint8_t number) {
  Message result = message(NONE_TYPE, TAP);
  result.midiChannel = channel - 1;
  result.ccNumber = number;
  return result;
}

static void setName(PresetName target, const char *name) {
  memset(target, 0, sizeof(PresetName));
  strncpy(target, name, sizeof(PresetName) - 1);
}

ControllerPreset makePreset(const char *name,
                            std::initializer_list<Message> messages,
                            const char *toggleName) {
  ControllerPreset preset;
  setName(preset.presetName, name);
  setName(preset.toggleName, toggleName);
  int slot = 0;
  for (const Message &next : messages) {
    preset.messages[slot++] = next;
  }
  return preset;
}

uint16_t loopBits(const char *loops) {
  uint16_t bits = 0;
  for (int i = 0; i < 9 && loops[i]; i++) {
    if (loops[i] == '1') {
      bits |= 1 << i;
    }
  }
  return bits;
}

std::string hex(const std::vector<uint8_t> &bytes) {
  std::string result;
  char text[4];
  for (uint8_t value : bytes) {
    snprintf(text, sizeof(text), "%02X", value);
    result += result.empty() ? "" : " ";
    result += text;
  }
  return result;
}

// CC 23 with loops 1-5 and CC 24 with the rest, on channel 15.
std::string rackPair(const char *loops) {
  uint16_t bits = loopBits(loops);
  return hex({0xbe, 23, (uint8_t)(bits & 0x1f)}) + ", " +
         hex({0xbe, 24, (uint8_t)(bits >> 5)});
}

// The firmware image

struct Pedal::Image {
  void *handle;
  void (*setup)();
  void (*loop)();
  PedalState *(*state)();
  Settings *(*settings)();
  PseudoBank *(*bank)();
  uint8_t *(*page)();
  void (*namLink)(int ready, int preset);
  const char *(*namSent)();
  const char *(*namChanged)();
  const char *(*namWaiting)();
  int (*namReply)(uint8_t result, const uint8_t *data, uint8_t length);
  void (*namEvent)(uint8_t kind, uint16_t index, int16_t value);
  void (*namNote)(uint16_t index, int16_t value);
  void (*namLearn)(int on);
  const char *(*namLearnLine)();
};

static std::string buildFolder() {
  char path[4096];
  uint32_t size = sizeof(path);
  if (_NSGetExecutablePath(path, &size) != 0) {
    fprintf(stderr, "sim: the path of the executable is too long\n");
    exit(2);
  }
  std::string folder = path;
  return folder.substr(0, folder.rfind('/'));
}

// A library loaded twice is the same image, with its globals as they are: a
// boot loads a copy under a name of its own, and so gets its globals fresh.
static void *loadFirmware() {
  static int boots = 0;
  std::string folder = buildFolder();
  std::string copy = folder + "/boot-" + std::to_string(getpid()) + "-" +
                     std::to_string(boots++) + ".dylib";
  {
    std::ifstream in(folder + "/libfirmware.dylib", std::ios::binary);
    std::ofstream out(copy, std::ios::binary);
    out << in.rdbuf();
  }
  void *handle = dlopen(copy.c_str(), RTLD_NOW | RTLD_LOCAL);
  unlink(copy.c_str());
  if (!handle) {
    fprintf(stderr, "sim: can't load the firmware: %s\n", dlerror());
    exit(2);
  }
  return handle;
}

template <class T> static void symbol(void *handle, const char *name, T *out) {
  *out = (T)dlsym(handle, name);
  if (!*out) {
    fprintf(stderr, "sim: the firmware has no %s\n", name);
    exit(2);
  }
}

// The pin of each switch, 1-8: switches.cpp attaches its Bounce objects to
// {17, 16, 15, 14, 21, 20, 19, 18} from the end.
static const uint8_t SWITCH_PINS[8] = {18, 19, 20, 21, 14, 15, 16, 17};

static Pedal *onlyPedal = nullptr;

bool simPressedReadsHigh = false;

static void setSwitch(int sw, bool pressed) {
  sim::pins[SWITCH_PINS[sw - 1]] = pressed == simPressedReadsHigh ? 1 : 0;
}

Pedal::Pedal() {
  if (onlyPedal) {
    fprintf(stderr, "sim: one Pedal per scenario\n");
    exit(2);
  }
  onlyPedal = this;
  for (int sw = 1; sw <= 8; sw++) {
    setSwitch(sw, false);
  }
  sim::display.onTx = [this](uint8_t value) { display.receive(value); };
}

Pedal::~Pedal() {
  powerOff();
  for (const std::string &error : display.errors) {
    simFail("display", 0, error);
  }
  if (sim::usb.badSysexBytes) {
    simFail("usb", 0, "SysEx data bytes over 0x7F: " +
                          std::to_string(sim::usb.badSysexBytes));
  }
  if (sim::fram.outOfRange) {
    simFail("fram", 0, "reads or writes past the end of the FRAM: " +
                           std::to_string(sim::fram.outOfRange));
  }
  // The firmware gives its ports buffer enough for all it sends at once.
  if (sim::din.blockedMicros || sim::display.blockedMicros) {
    simFail("serial", 0,
            "loop() waited for a full transmit buffer: MIDI " +
                std::to_string(sim::din.blockedMicros / 1000.0) + " ms, display " +
                std::to_string(sim::display.blockedMicros / 1000.0) + " ms");
  }
  if (getenv("SIM_STATS")) {
    printf("    stats: most bytes waiting to be sent: MIDI %d of %d, display %d of %d\n",
           (int)sim::din.maxBacklog, (int)sim::din.txCapacity,
           (int)sim::display.maxBacklog, (int)sim::display.txCapacity);
  }
  if (sim::fram.writesIgnored) {
    simFail("fram", 0, "writes without write-enable: " +
                           std::to_string(sim::fram.writesIgnored));
  }
  sim::display.onTx = nullptr;
  onlyPedal = nullptr;
}

void Pedal::factory() {
  boot();
  powerOff();
}

void Pedal::bootKeepingSwitches() {
  keepSwitches = true;
  boot();
  keepSwitches = false;
}

void Pedal::boot(DisplayAtBoot displayAtBoot) {
  powerOff();
  sim::powerCycle();
  if (displayAtBoot == DISPLAY_POWERS_ON) {
    display.powerOn();
  }
  image = new Image();
  image->handle = loadFirmware();
  symbol(image->handle, "sim_setup", &image->setup);
  symbol(image->handle, "sim_loop", &image->loop);
  symbol(image->handle, "sim_state", &image->state);
  symbol(image->handle, "sim_settings", &image->settings);
  symbol(image->handle, "sim_bank", &image->bank);
  symbol(image->handle, "sim_page", &image->page);
  symbol(image->handle, "sim_nam_link", &image->namLink);
  symbol(image->handle, "sim_nam_sent", &image->namSent);
  symbol(image->handle, "sim_nam_changed", &image->namChanged);
  symbol(image->handle, "sim_nam_waiting", &image->namWaiting);
  symbol(image->handle, "sim_nam_reply", &image->namReply);
  symbol(image->handle, "sim_nam_event", &image->namEvent);
  symbol(image->handle, "sim_nam_note", &image->namNote);
  symbol(image->handle, "sim_nam_learn", &image->namLearn);
  symbol(image->handle, "sim_nam_learn_line", &image->namLearnLine);
  mark();
  image->setup();
  run(Display::BOOT_MS + 300);
  bootDin = din();
  mark();
}

void Pedal::powerOff() {
  if (!image) {
    return;
  }
  // The image stays loaded, unused: unloading it leaves the sanitizer's
  // marks behind for whatever is loaded in its place.
  delete image;
  image = nullptr;
  if (keepSwitches) {
    return;
  }
  for (int sw = 1; sw <= 8; sw++) {
    setSwitch(sw, false);
  }
}

void Pedal::powerCycle() {
  powerOff();
  boot();
}

void Pedal::step() {
  display.poll();
  if (image) {
    uint64_t start = sim::now();
    image->loop();
    longestLoopMs = std::max(longestLoopMs, (sim::now() - start) / 1000.0);
  }
  sim::advance(LOOP_MICROS);
}

// A step that keeps loop() busy for long (a factory reset) must not eat the
// time that is meant to come after it.
void Pedal::settle(uint32_t ms) {
  run(1);
  run(ms);
}

void Pedal::run(uint32_t ms) {
  uint64_t end = sim::now() + ms * 1000ull;
  while (sim::now() < end) {
    step();
  }
}

void Pedal::down(int sw) { setSwitch(sw, true); }
void Pedal::up(int sw) { setSwitch(sw, false); }

void Pedal::press(int sw, uint32_t holdMs) {
  down(sw);
  run(holdMs);
  up(sw);
  run(SETTLE_MS);
}

void Pedal::pressPair(int first, int second, uint32_t holdMs, uint32_t gapMs) {
  down(first);
  run(gapMs);
  down(second);
  run(holdMs);
  up(first);
  up(second);
  run(SETTLE_MS);
}

void Pedal::touch(uint8_t id) {
  display.touch(id, false);
  settle(60);
}

void Pedal::touchDown(uint8_t id) {
  display.touch(id, true);
  run(5);
}

void Pedal::touchUp(uint8_t id) {
  display.touch(id, false);
  run(5);
}

void Pedal::open(uint8_t page) {
  display.open(page);
  settle(80);
}

void Pedal::keyboard(uint8_t id, const std::string &text) {
  display.keyboard(id, text);
  settle(60);
}

void Pedal::mark() {
  dinMark = sim::din.tx.size();
  usbMark = sim::usb.out.size();
  framMark = sim::fram.log.size();
  display.setMark();
  longestLoopMs = 0;
}

std::vector<MidiOut> Pedal::dinMessages() const {
  std::vector<MidiOut> result;
  const std::vector<sim::TxByte> &tx = sim::din.tx;
  size_t i = dinMark;
  while (i < tx.size()) {
    uint8_t status = tx[i].value;
    size_t length = 1;
    if (status == 0xf0) {
      while (i + length < tx.size() && tx[i + length - 1].value != 0xf7) {
        length++;
      }
    } else if (status >= 0x80 && status < 0xf0) {
      uint8_t type = status & 0xf0;
      length = type == 0xc0 || type == 0xd0 ? 2 : 3;
    }
    std::vector<uint8_t> bytes;
    for (size_t k = 0; k < length && i + k < tx.size(); k++) {
      bytes.push_back(tx[i + k].value);
    }
    result.push_back({tx[i].at / 1000.0, hex(bytes)});
    i += length;
  }
  return result;
}

std::string Pedal::din() const {
  std::string result;
  for (const MidiOut &next : dinMessages()) {
    result += (result.empty() ? "" : ", ") + next.bytes;
  }
  return result;
}

std::string Pedal::usb() const {
  std::string result;
  for (size_t i = usbMark; i < sim::usb.out.size(); i++) {
    const std::vector<uint8_t> &bytes = sim::usb.out[i].bytes;
    if (bytes[0] != 0xf0) {
      result += (result.empty() ? "" : ", ") + hex(bytes);
    }
  }
  return result;
}

std::vector<std::vector<uint8_t>> Pedal::sysexOut() const {
  std::vector<std::vector<uint8_t>> result;
  for (size_t i = usbMark; i < sim::usb.out.size(); i++) {
    const std::vector<uint8_t> &bytes = sim::usb.out[i].bytes;
    if (bytes[0] == 0xf0) {
      result.emplace_back(bytes.begin() + 1, bytes.end() - 1);
    }
  }
  return result;
}

void Pedal::midiIn(std::initializer_list<uint8_t> bytes) {
  for (uint8_t value : bytes) {
    sim::din.rx.push_back(value);
  }
  run(10);
}

void Pedal::sysex(uint8_t request, const std::vector<uint8_t> &payload) {
  std::vector<uint8_t> bytes = {0xf0, 23, request};
  bytes.insert(bytes.end(), payload.begin(), payload.end());
  bytes.push_back(0xf7);
  sysexRaw(bytes);
}

void Pedal::sysexRaw(const std::vector<uint8_t> &bytes) {
  sim::usb.in.push_back(bytes);
  settle(20);
}

static void needRunning(bool running) {
  if (!running) {
    fprintf(stderr, "sim: the pedal is off\n");
    exit(2);
  }
}

PedalState &Pedal::state() {
  needRunning(running());
  return *image->state();
}

Settings &Pedal::settings() {
  needRunning(running());
  return *image->settings();
}

PseudoBank &Pedal::bank() {
  needRunning(running());
  return *image->bank();
}

uint8_t Pedal::page() {
  needRunning(running());
  return *image->page();
}

std::string Pedal::loops() {
  std::string result;
  for (int i = 0; i < 9; i++) {
    result += state().loops & (1 << i) ? '1' : '0';
  }
  return result;
}

// The FRAM

static void needOff(bool running) {
  if (running) {
    fprintf(stderr, "sim: store into the FRAM while the pedal is off\n");
    exit(2);
  }
}

static bool hasMarker(uint32_t address, const char *marker) {
  return !memcmp(sim::fram.bytes + address, marker, 4);
}

void Pedal::storePreset(uint8_t index, const ControllerPreset &preset,
                        bool onOff) {
  needOff(running());
  // The first boot of this firmware zeroes the options.
  if (onOff && !hasMarker(layout::STATE_FORMAT, "TCS1")) {
    fprintf(stderr, "sim: an On/Off preset needs factory() first\n");
    exit(2);
  }
  memcpy(fram() + layout::PRESETS + sizeof(ControllerPreset) * index, &preset,
         sizeof(ControllerPreset));
  fram()[layout::OPTIONS + index] = onOff ? 1 : 0;
}

ControllerPreset Pedal::storedPreset(uint8_t index) const {
  ControllerPreset preset;
  memcpy(&preset,
         sim::fram.bytes + layout::PRESETS + sizeof(ControllerPreset) * index,
         sizeof(ControllerPreset));
  return preset;
}

void Pedal::storeRackPreset(uint8_t index, const char *name,
                            const char *loops) {
  needOff(running());
  RackPreset preset;
  setName(preset.presetName, name);
  for (int i = 0; i < 9 && loops[i]; i++) {
    preset.loops[i] = toggleOf(loops[i]);
  }
  memcpy(fram() + layout::RACK_PRESETS + sizeof(RackPreset) * index, &preset,
         sizeof(RackPreset));
}

RackPreset Pedal::storedRackPreset(uint8_t index) const {
  RackPreset preset;
  memcpy(&preset,
         sim::fram.bytes + layout::RACK_PRESETS + sizeof(RackPreset) * index,
         sizeof(RackPreset));
  return preset;
}

void Pedal::storeLoopName(uint8_t loop, const char *name) {
  needOff(running());
  setName((char *)fram() + layout::LOOP_NAMES + sizeof(PresetName) * loop,
          name);
}

void Pedal::storeBankName(uint8_t bank, const char *name) {
  needOff(running());
  setName((char *)fram() + layout::BANK_NAMES + sizeof(PresetName) * bank,
          name);
}

void Pedal::storeLink(uint8_t index, uint8_t type, uint8_t target,
                      bool momentary) {
  needOff(running());
  if (!hasMarker(layout::LINKS_FORMAT, "TLK1")) {
    fprintf(stderr, "sim: storeLink needs factory() first\n");
    exit(2);
  }
  fram()[layout::LINKS + 2 * index] = type | (momentary ? 0x40 : 0);
  fram()[layout::LINKS + 2 * index + 1] = target;
}

void Pedal::storeSlot(uint8_t view, uint8_t slot, uint8_t type, uint8_t target,
                      bool momentary) {
  needOff(running());
  if (!hasMarker(layout::VIEWS_FORMAT, "TVW4")) {
    fprintf(stderr, "sim: storeSlot needs factory() first\n");
    exit(2);
  }
  uint32_t address = layout::VIEWS + 16 * view + 2 * slot;
  fram()[address] = type | (momentary ? 0x40 : 0);
  fram()[address + 1] = target;
}

void Pedal::clearView(uint8_t view) {
  for (uint8_t slot = 0; slot < 8; slot++) {
    storeSlot(view, slot, 0, 0);
  }
}

std::string Pedal::framWrites() const {
  std::string result;
  for (size_t i = framMark; i < sim::fram.log.size(); i++) {
    const sim::Fram::Write &write = sim::fram.log[i];
    result += (result.empty() ? "" : " ") + std::to_string(write.address) +
              "+" + std::to_string(write.size);
  }
  return result;
}

bool Pedal::wroteFram(uint32_t address, uint32_t size) const {
  for (size_t i = framMark; i < sim::fram.log.size(); i++) {
    const sim::Fram::Write &write = sim::fram.log[i];
    if (write.address == address && write.size == size) {
      return true;
    }
  }
  return false;
}

// The NAMplifire

static void needRunning(bool running, const char *what) {
  if (!running) {
    fprintf(stderr, "sim: %s needs the firmware running\n", what);
    exit(2);
  }
}

void Pedal::namLink(bool ready, int16_t preset) {
  needRunning(running(), "namLink");
  image->namLink(ready, preset);
  run(50);
}

std::string Pedal::namSent() {
  needRunning(running(), "namSent");
  return image->namSent();
}

std::string Pedal::namChanged() {
  needRunning(running(), "namChanged");
  return image->namChanged();
}

std::string Pedal::namWaiting() {
  needRunning(running(), "namWaiting");
  return image->namWaiting();
}

bool Pedal::namReply(uint8_t result, const std::vector<uint8_t> &data,
                     uint32_t runMs) {
  needRunning(running(), "namReply");
  bool answered = image->namReply(result, data.data(), (uint8_t)data.size());
  run(runMs);
  return answered;
}

bool Pedal::namReplyValues(std::initializer_list<int16_t> values) {
  std::vector<uint8_t> data;
  for (int16_t value : values) {
    data.push_back((uint8_t)value);
    data.push_back((uint8_t)((uint16_t)value >> 8));
  }
  return namReply(0, data);
}

void Pedal::namEvent(uint8_t kind, uint16_t index, int16_t value) {
  needRunning(running(), "namEvent");
  image->namEvent(kind, index, value);
  run(50);
}

void Pedal::namNote(uint16_t index, int16_t value) {
  needRunning(running(), "namNote");
  image->namNote(index, value);
  run(50);
}

void Pedal::namLearn(bool on) {
  needRunning(running(), "namLearn");
  image->namLearn(on);
  run(50);
}

std::string Pedal::namLearnLine() {
  needRunning(running(), "namLearnLine");
  return image->namLearnLine();
}
