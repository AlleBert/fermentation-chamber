// Host-side stub of the Arduino API. Used ONLY by tests/host.
//
// It exists so the four control-layer translation units (ControlLogic,
// HumidityControl, PIDAutotune, SafetyManager) compile with g++ and can be
// driven by a fake clock. The fake clock is the whole point: PID tuning,
// temporal-PWM duty, anti-windup and the FOPDT extraction are numeric
// properties that a wall-clock simulator cannot measure deterministically.
//
// Deliberately faithful where the tests depend on it:
//   - millis() advances only when a test says so;
//   - Serial output is captured, so log-throttling bugs are assertable;
//   - String(float, decimals) formats like the real one, because the safety
//     messages are compared as text.
#ifndef TEST_HOST_ARDUINO_H
#define TEST_HOST_ARDUINO_H

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

// ArduinoJson reads these before its own headers; ControlLogic.cpp includes
// Config.h (and therefore this file) before <ArduinoJson.h>.
#define ARDUINOJSON_ENABLE_STD_STRING 1
#define ARDUINOJSON_ENABLE_ARDUINO_STRING 1

// The Arduino core exposes these from math.h as globals; the firmware calls
// isnan() unqualified.
using std::isinf;
using std::isnan;

typedef bool boolean;
typedef uint8_t byte;

// --------------------------------------------------------------- fake clock
extern unsigned long g_millis_now;
unsigned long millis();
void clockSet(unsigned long ms);
void clockAdvance(unsigned long ms);

// ---------------------------------------------------------- serial capture
extern std::string g_serial;
void serialClear();
bool serialHas(const char *needle);
size_t serialCount(const char *needle);

// ------------------------------------------------------------------- String
class String {
public:
  std::string s;
  String() {}
  String(const char *p) : s(p ? p : "") {}
  String(const std::string &p) : s(p) {}
  String(char c) : s(1, c) {}
  String(int v) : s(std::to_string(v)) {}
  String(unsigned v) : s(std::to_string(v)) {}
  String(float v, int decimals = 2) {
    char b[64];
    snprintf(b, sizeof b, "%.*f", decimals, v);
    s = b;
  }
  const char *c_str() const { return s.c_str(); }
  unsigned int length() const { return (unsigned int)s.size(); }
  bool isEmpty() const { return s.empty(); }
  void operator+=(const String &o) { s += o.s; }
  void operator+=(const char *o) { s += o; }
  void operator+=(char c) { s += c; }
  // ArduinoJson's serializer writes into a ::String through concat(), and the
  // deserializer calls clear()/reserve() the way the real Arduino String does.
  bool concat(const char *p, unsigned int n) {
    if (!p)
      return false;
    s.append(p, n);
    return true;
  }
  bool concat(const String &o) { return concat(o.c_str(), o.length()); }
  bool concat(char c) { s += c; return true; }
  void clear() { s.clear(); }
  bool reserve(unsigned int n) { s.reserve(n); return true; }
  void truncate(unsigned int n) { if (n < s.size()) s.resize(n); }
  bool operator==(const String &o) const { return s == o.s; }
  bool operator!=(const String &o) const { return s != o.s; }
  float toFloat() const { return strtof(s.c_str(), nullptr); }
  int toInt() const { return atoi(s.c_str()); }
};
inline String operator+(const String &a, const String &b) { return String(a.s + b.s); }
inline String operator+(const String &a, const char *b) { return String(a.s + b); }
inline String operator+(const char *a, const String &b) { return String(std::string(a) + b.s); }

class SerialStub {
public:
  void printf(const char *fmt, ...);
  void print(const char *s) { g_serial += s; }
  void print(const String &s) { print(s.c_str()); }
  void print(int v) { g_serial += std::to_string(v); }
  void print(float v) {
    char b[32];
    snprintf(b, sizeof b, "%.2f", v);
    g_serial += b;
  }
  void println() { g_serial += '\n'; }
  void println(const char *s) {
    g_serial += s;
    g_serial += '\n';
  }
  void println(const String &s) { println(s.c_str()); }
  void println(int v) {
    print(v);
    g_serial += '\n';
  }
  void println(float v) {
    print(v);
    g_serial += '\n';
  }
};
extern SerialStub Serial;

// ------------------------------------------------------------------ Arduino
#ifndef constrain
#define constrain(amt, low, high)                                                                              \
  ((amt) < (low) ? (low) : ((amt) > (high) ? (high) : (amt)))
#endif
#define PROGMEM
#define LOW 0
#define HIGH 1
#define OUTPUT 1
#define INPUT 0
#define INPUT_PULLUP 2

// File modes used by PIDAutotune (they come from FS.h on the device).
#define FILE_READ "r"
#define FILE_WRITE "w"
#define FILE_APPEND "a"

#endif // TEST_HOST_ARDUINO_H
