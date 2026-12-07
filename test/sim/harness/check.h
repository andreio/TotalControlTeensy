#pragma once

// Scenarios and their checks. A scenario is a function; it runs in a process
// of its own, so a crash (or a sanitizer report) fails that scenario only.

#include <string>

void simFail(const char *file, int line, const std::string &message);
// The scenario goes on after a failed check, to show what else is wrong.

inline std::string simText(const std::string &value) { return value; }
inline std::string simText(const char *value) { return value; }
inline std::string simText(bool value) { return value ? "true" : "false"; }
template <class T> std::string simText(const T &value) {
  return std::to_string(value);
}

template <class A, class B>
void simCheckEq(const char *file, int line, const char *what, const A &actual,
                const B &expected) {
  std::string a = simText(actual);
  std::string e = simText(expected);
  if (a != e) {
    simFail(file, line, std::string(what) + "\n      is       " + a +
                            "\n      expected " + e);
  }
}

#define CHECK(condition)                                                       \
  do {                                                                         \
    if (!(condition)) {                                                        \
      simFail(__FILE__, __LINE__, "not true: " #condition);                    \
    }                                                                          \
  } while (0)

#define CHECK_EQ(actual, expected)                                             \
  simCheckEq(__FILE__, __LINE__, #actual, (actual), (expected))

struct SimScenario {
  SimScenario(const char *name, void (*run)());
};

#define SIM_JOIN2(a, b) a##b
#define SIM_JOIN(a, b) SIM_JOIN2(a, b)
#define SCENARIO(name)                                                         \
  static void SIM_JOIN(scenario, __LINE__)();                                  \
  static SimScenario SIM_JOIN(registered, __LINE__)(name,                      \
                                                    SIM_JOIN(scenario, __LINE__)); \
  static void SIM_JOIN(scenario, __LINE__)()

#define CHECK_BETWEEN(actual, low, high)                                       \
  do {                                                                         \
    double simValue = (actual);                                                \
    if (simValue < (low) || simValue > (high)) {                               \
      simFail(__FILE__, __LINE__,                                              \
              std::string(#actual) + "\n      is       " +                     \
                  std::to_string(simValue) + "\n      expected " +             \
                  std::to_string((double)(low)) + " to " +                     \
                  std::to_string((double)(high)));                             \
    }                                                                          \
  } while (0)
