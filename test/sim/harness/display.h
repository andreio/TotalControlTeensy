#pragma once

// A model of the Nextion display, as far as the firmware can tell: it takes
// the firmware's commands, keeps what they set, reports a page when it has
// loaded (66) and sends the touches and keyboard texts the test asks for.
// It knows the pages and components of the real display from
// src/nextion_ids.h, and the text lengths from display/FIRMWARE-INTERFACE.md:
// a command for a component the shown page doesn't have, a text that doesn't
// fit and a command it can't read are errors, which fail the scenario.

#include <cstdint>
#include <map>
#include <string>
#include <vector>

struct DisplayCommand {
  uint64_t at;  // microseconds
  uint8_t page; // the page shown when it came
  std::string text;
};

// How the pages `assign` and `message` come up. Not set: everything shown
// and whatever was sent before still there, as the display was. Set: as the
// display is built now, whose load code hides the optional parts and blanks
// the texts:
// - assign: kS3, kS4, kS5, pickBtn and mom hidden; tgtT and topF0 empty;
//   kS0-kS2 dark.
// - message: omni, omniT, loopsBtn and loopsT hidden; numT, valT, chanT,
//   numL and valL empty; chanL says CHANNEL and mtypeX says MORE.
// The firmware has to set all of it after every load either way. main.cpp
// runs the page scenarios both ways.
extern bool simPartsStartHidden;

class Display {
public:
  // Power on: the display takes BOOT_MS to start, and drops what it is sent
  // meanwhile. Then it sends its startup message, shows page 0 and reports
  // it.
  static const uint32_t BOOT_MS = 300;
  // A page reports this long after it was asked for.
  static const uint32_t LOAD_MS = 15;
  // The same for this display: a real one may take far longer to draw a
  // page of full-screen pictures, and loads the pages it is asked for one
  // after the other.
  uint32_t loadMs = LOAD_MS;

  void powerOn();
  // A byte from the firmware.
  void receive(uint8_t value);
  // Hands the firmware what is due by now.
  void poll();

  // What the user does. `open`: the display changes the page by itself (a
  // button with navigation of its own, the keyboard closing).
  void open(uint8_t page);
  void touch(uint8_t id, bool pressed);
  // OK on the keyboard for a field of the shown page: the text report, then
  // the page again.
  void keyboard(uint8_t id, const std::string &text);
  // Any bytes, as from the display: noise, broken messages.
  void send(const std::vector<uint8_t> &bytes);

  uint8_t page() const { return shown; }
  // The value of "loop3.picc" on the shown page, as it was sent last: digits,
  // or a text with its quotes. Empty when it was never sent.
  std::string attr(const std::string &name) const;
  std::string attr(uint8_t page, const std::string &name) const;
  // "loop3" -> its txt, unquoted and unescaped.
  std::string text(const std::string &component) const;
  // False after `vis name,0`, until the page loads again.
  bool visible(const std::string &component) const;
  // The firmware has sent a `vis` for it since the page loaded.
  bool visSaid(const std::string &component) const;
  int sys(int index) const { return sysValues[index]; }

  // Everything since power-on, and since the mark.
  std::vector<DisplayCommand> commands;
  size_t mark = 0;
  void setMark() { mark = commands.size(); }
  // The commands since the mark, one per line.
  std::string log() const;
  bool sent(const std::string &command) const;
  // How many commands since the mark start with this.
  int count(const std::string &prefix) const;

  std::vector<std::string> errors;

  // An older display project on the pedal: it has only the first pageCount
  // pages, and lacks these components (page, name in lower case). It
  // answers a command it can't do with Nextion's error code (bkcmd 2): 03
  // for a page, 1A for a component. Such commands are then not errors of
  // the scenario.
  uint8_t pageCount = 21;
  std::vector<std::pair<uint8_t, std::string>> missing;
  bool olderProject = false;
  // With bkcmd 0 it answers nothing to a command it can't do.
  bool errorReturns = true;
  // A display that is wired to listen only: it never reports a page.
  bool reportsPages = true;

private:
  struct Reply {
    uint64_t due;
    std::vector<uint8_t> bytes;
  };
  bool on = false;
  bool booting = false;
  uint64_t readyAt = 0;
  uint8_t shown = 0;
  int sysValues[3] = {4, 0, 4};
  std::string partial;
  uint8_t terminators = 0;
  std::vector<Reply> replies;
  uint64_t busyUntil = 0; // loading a page
  std::map<uint8_t, std::map<std::string, std::string>> attrs;
  std::map<std::string, bool> hidden; // on the shown page
  std::map<std::string, bool> said;   // a vis came since it loaded

  void load(uint8_t page);
  void reply(std::vector<uint8_t> bytes, uint32_t afterMs);
  void run(const std::string &command);
  void error(const std::string &what, const std::string &command);
  bool hasComponent(const std::string &name) const;
  void checkText(const std::string &name, const std::string &value,
                 const std::string &command);
  void checkFit(const std::string &name, const std::string &value,
                const std::string &command);
};
