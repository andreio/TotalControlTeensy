#pragma once

// The pedal on the bench: the firmware's real setup() and loop() running
// against the simulated hardware (hw/sim_hw.h) and display (display.h).
//
// The firmware is a shared library that is loaded anew for every boot, so a
// power cycle starts it from scratch, as on the pedal; the FRAM, and the
// clock, go on.
//
// Switches are numbered 1-8 as on the pedal (5-8 are the bottom row), MIDI
// channels 1-16, loops as a text of nine characters, L1-L7 then S1 and S2:
// "110000000" is L1 and L2 on.

#include "../hw/sim_hw.h"
#include "check.h"
#include "display.h"
#include <initializer_list>
#include <string>
#include <vector>

// The firmware's own types and display ids.
#include <types.h>
#ifndef SIM_NEXTION_IDS
#define SIM_NEXTION_IDS
#include <nextion_ids.h>
#include <nextion_fonts.h>
#endif

// Where things are in the FRAM, written down here a second time: nothing
// that a pedal already holds may move.
namespace layout {
const uint32_t PRESETS = 1000;       // 128 x 154 bytes
const uint32_t OPTIONS = 21000;      // 128 x 1 byte
const uint32_t STATE_FORMAT = 21128; // "TCS1"
const uint32_t STATE = 21200;        // 34 bytes in firmware 1.1
const uint32_t SETTINGS = 22000;     // 12 bytes in firmware 1.1 ("TSE1")
const uint32_t LINKS_FORMAT = 23000; // "TLK1"
const uint32_t LINKS = 23004;        // 128 x 2 bytes
const uint32_t VIEWS_FORMAT = 23500; // "TVW4" ("TVW3": four views; "TVW2": blocks of table 1.4; "TVW1": three views)
const uint32_t VIEWS = 23504;        // 5 x 8 x 2 bytes, the fifth the Looper view's slots (4 for "TVW2"/"TVW3", 3 for "TVW1")
const uint32_t FLOW_FORMAT = 23600;  // "TFL1"
const uint32_t FLOW = 23604;         // how many views, then 8 views
const uint32_t RACK_PRESETS = 50000; // 128 x 18 bytes
const uint32_t BANK_NAMES = 60000;   // 16 x 9 bytes
const uint32_t RACK_BANK_NAMES = 62000;
const uint32_t LOOP_NAMES = 64000;   // 9 x 9 bytes
} // namespace layout

// Messages, as the editor would make them.
Message pc(MSG_ACTION action, uint8_t channel, uint8_t program,
           bool allChannels = false);
Message cc(MSG_ACTION action, uint8_t channel, uint8_t number, uint8_t value);
// Nine characters: '1' on, '0' off, '-' keep, 't' toggle.
Message loopsMsg(MSG_ACTION action, const char *loops);
Message rackMsg(MSG_ACTION action, uint8_t rackPreset, bool toggle = false);
Message noteMsg(MSG_ACTION action, uint8_t channel, uint8_t note,
                uint8_t velocity, bool off = false);
Message realtimeMsg(MSG_ACTION action, uint8_t option);
Message delayMsg(MSG_ACTION action, uint8_t tensOfMs);
Message bankMsg(MSG_ACTION action, uint8_t option, uint8_t bank = 0);
Message presetMsg(MSG_ACTION action, uint8_t target, bool toggle = false);
Message pcScroll(MSG_ACTION action, uint8_t channel, uint8_t low, uint8_t high,
                 bool down = false);
Message ccScroll(MSG_ACTION action, uint8_t channel, uint8_t number,
                 uint8_t low, uint8_t high, uint8_t step, bool down = false);
Message taeMsg(MSG_ACTION action, uint8_t function, uint8_t stateOrRig);
Message modeMsg(MSG_ACTION action, uint8_t mode);
// A Tap message: a CC 127 on every press, and a tap of the tempo.
Message tapMsg(uint8_t channel, uint8_t number);
ControllerPreset makePreset(const char *name,
                            std::initializer_list<Message> messages,
                            const char *toggleName = "");

// "BE 17 03, BE 18 00": the CC pair that sends these loops to the rack.
std::string rackPair(const char *loops);
uint16_t loopBits(const char *loops);
std::string hex(const std::vector<uint8_t> &bytes);

struct MidiOut {
  double ms; // when the firmware wrote its first byte
  std::string bytes;
};

// How the footswitches are wired. Not set: a pressed switch pulls its pin
// low (it reads high at rest, by the pull-up). Set: a pressed switch reads
// high and one at rest low, as on the owner's pedal. main.cpp runs every
// scenario both ways.
extern bool simPressedReadsHigh;

enum DisplayAtBoot {
  DISPLAY_POWERS_ON, // with the pedal, as when it is plugged in
  DISPLAY_STAYS_ON,  // only the Teensy restarts, as after an upload
  DISPLAY_ABSENT,
};

class Pedal {
public:
  // A blank FRAM (all zero), all switches up, nothing powered.
  Pedal();
  // Fails the scenario if the display saw a command it can't take, a SysEx
  // went out with a data byte over 0x7F, the FRAM was read or written
  // outside itself or written without its write-enable, or loop() had to
  // wait for a serial port's transmit buffer.
  ~Pedal();

  Display display;

  // Power

  // First boot on the FRAM as it is, then off again: the FRAM is as this
  // firmware formats it.
  void factory();
  // Loads the firmware, runs setup() and then loop() until the display has
  // started and is drawn. Forgets what was sent meanwhile (mark()).
  void boot(DisplayAtBoot displayAtBoot = DISPLAY_POWERS_ON);
  // The same with the switches as they are: boot() starts with all of them
  // up, this with whatever is held down.
  void bootKeepingSwitches();
  // What went out on DIN during the last boot.
  std::string bootDin;
  void powerOff();
  void powerCycle();
  bool running() const { return image != nullptr; }

  // Time

  // Runs loop() for this long. One loop() takes LOOP_MICROS, plus what the
  // firmware waits for the FRAM and for full serial buffers.
  void run(uint32_t ms);
  double ms() const { return sim::now() / 1000.0; }
  static const uint32_t LOOP_MICROS = 250;
  // The longest single loop() since the mark: how long the firmware kept
  // everything else waiting (the FRAM, a full serial buffer).
  double longestLoopMs = 0;

  // Footswitches

  void down(int sw);
  void up(int sw);
  // Down, held for holdMs, up, and long enough after it for the release to
  // count.
  void press(int sw, uint32_t holdMs = 50);
  // Two switches down within gapMs of each other, both up after holdMs.
  void pressPair(int first, int second, uint32_t holdMs = 50,
                 uint32_t gapMs = 5);
  static const uint32_t SETTLE_MS = 50;

  // The display

  // A touch on the shown page that reports its release, and time for the
  // firmware to act on it.
  void touch(uint8_t id);
  // The press alone (steppers act on it and repeat while held), the release
  // alone.
  void touchDown(uint8_t id);
  void touchUp(uint8_t id);
  // The display goes to a page by itself; time for it to report and for the
  // firmware to fill it.
  void open(uint8_t page);
  // A Home button that runs `page sys1`: the view page shown last.
  void home() { open((uint8_t)display.sys(1)); }
  void keyboard(uint8_t id, const std::string &text);

  // MIDI

  // Forgets everything sent so far: MIDI, display commands, FRAM writes.
  void mark();
  // DIN since the mark: "C0 05, BE 17 03, BE 18 00".
  std::string din() const;
  std::vector<MidiOut> dinMessages() const;
  // USB since the mark, without SysEx.
  std::string usb() const;
  // The SysEx answers since the mark, each without F0 and F7.
  std::vector<std::vector<uint8_t>> sysexOut() const;
  // MIDI in on the DIN port.
  void midiIn(std::initializer_list<uint8_t> bytes);
  // A SysEx from the editor: F0, the device, the request, the payload, F7.
  // Then time for the firmware to answer.
  void sysex(uint8_t request, const std::vector<uint8_t> &payload = {});
  // Any bytes as one SysEx message (F0 and F7 included by the caller).
  void sysexRaw(const std::vector<uint8_t> &bytes);

  // The firmware's state (only while it runs)

  PedalState &state();
  Settings &settings();
  PseudoBank &bank();
  uint8_t page(); // the page the firmware believes is shown
  std::string loops();

  // The FRAM. Stored values are read by the firmware at boot (the shown
  // bank is in its RAM): store while the pedal is off.

  uint8_t *fram() { return sim::fram.bytes; }
  // An On/Off preset, like the links and views below, needs the tables this
  // firmware makes at its first boot: call factory() first.
  void storePreset(uint8_t index, const ControllerPreset &preset,
                   bool onOff = false);
  ControllerPreset storedPreset(uint8_t index) const;
  // loops: nine characters, '1' on, '0' off.
  void storeRackPreset(uint8_t index, const char *name, const char *loops);
  RackPreset storedRackPreset(uint8_t index) const;
  void storeLoopName(uint8_t loop, const char *name);
  void storeBankName(uint8_t bank, const char *name);
  void storeLink(uint8_t index, uint8_t type, uint8_t target,
                 bool momentary = false);
  void storeSlot(uint8_t view, uint8_t slot, uint8_t type, uint8_t target,
                 bool momentary = false);
  void clearView(uint8_t view);
  // The FRAM writes since the mark, as "address+size" each: "21200+42".
  std::string framWrites() const;
  bool wroteFram(uint32_t address, uint32_t size) const;

  // The NAMplifire (only while the firmware runs). The simulator is built
  // without the link: a stand-in (harness/fw_shim.cpp) takes its place.

  // A NAMplifire of this schema there and ready, or none; its preset as POLL
  // has it (-1 unknown). What was known of it before is forgotten.
  void namLink(bool ready, int16_t preset = -1);
  // The requests the firmware sent it since the last call, in order: "SET
  // 259 1, GETN 27 1, LOAD 5, LIST 0 4".
  std::string namSent();
  // What the firmware passed on since the last call as changed by its own
  // requests, once answered (for the NAMplifire's pages, which raise no
  // event for them): "PARAM 259 1, PRESET 12".
  std::string namChanged();
  // The requests that wait for their answer, oldest first: those the
  // firmware sent and no namReply has answered yet, whether namSent has
  // told of them or not.
  std::string namWaiting();
  // Answers the request that waits longest: its result (0 ok) and data;
  // then runs the firmware for runMs. False when none waits.
  bool namReply(uint8_t result, const std::vector<uint8_t> &data = {},
                uint32_t runMs = 50);
  // ... ok, with these values (GETN, SET).
  bool namReplyValues(std::initializer_list<int16_t> values);
  // From POLL: kind 1, a parameter changed on the pedal; kind 2, a preset
  // (index 0, the preset as value). Then time to draw.
  void namEvent(uint8_t kind, uint16_t index, int16_t value);
  // Total Control's own NAMplifire pages set a value.
  void namNote(uint16_t index, int16_t value);
  // LEARN touched on, or off.
  void namLearn(bool on);
  // learnT as the firmware has it: the status of learn, or what it did.
  std::string namLearnLine();

private:
  struct Image;
  Image *image = nullptr;
  size_t dinMark = 0;
  size_t usbMark = 0;
  size_t framMark = 0;
  bool keepSwitches = false;
  void step();
  void settle(uint32_t ms);
};
