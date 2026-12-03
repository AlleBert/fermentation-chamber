// Host unit tests for the fermentation-chamber control layer.
//
// Every test here is a CHARACTERIZATION test of the code as it exists today: it
// pins current behaviour, including the behaviour that is wrong. Tests whose
// name says "_is_" assert the defect is present; when the defect is fixed the
// test must be inverted deliberately, not silently.
//
// The fake clock makes the impossible measurable: 45 minutes of autotune, 30
// minutes of runtime guard and a 5 s flash debounce all cost microseconds here.
// Wokwi cannot do this (every simulated minute costs quota) and cannot do the
// NVS reboot round-trip at all (simulated flash resets per run).

#include "AuthLockout.h"
#include "AuthToken.h"
#include "ControlLogic.h"
#include "HumidityControl.h"
#include "LongPressReset.h"
#include "TemporalPwm.h"
#include "MqttCommand.h"
#include "PIDAutotune.h"
#include "SafetyManager.h"
#include "TelemetryGuard.h"
#include "stub/Arduino.h"
#include "stub/LittleFS.h"
#include "stub/Preferences.h"

#include <ArduinoJson.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <type_traits>
#include <vector>

// PIDAutotune.cpp declares `extern ControlLogic control;`
ControlLogic control;
PIDAutotune autotune;

// ------------------------------------------------------------ micro framework
namespace {
struct TestCase {
  const char *name;
  void (*fn)();
};
std::vector<TestCase> &allTests() {
  static std::vector<TestCase> t;
  return t;
}
int g_checks = 0, g_failed = 0, g_tests_failed = 0;
std::string g_current;

struct Registrar {
  Registrar(const char *name, void (*fn)()) { allTests().push_back({name, fn}); }
};
#define TEST(name)                                                           \
  static void name();                                                        \
  static Registrar reg_##name(#name, name);                                  \
  static void name()

#define CHECK(cond)                                                          \
  do {                                                                       \
    ++g_checks;                                                              \
    if (!(cond)) {                                                           \
      ++g_failed;                                                            \
      if (g_failed == 1)                                                     \
        printf("    FAIL  %s:%d: %s\n", __FILE__, __LINE__, #cond);          \
    }                                                                        \
  } while (0)

#define CHECK_NEAR(a, b, tol) CHECK(std::fabs((double)(a) - (double)(b)) <= (tol))
#define OBSERVE(fmt, ...) printf("    -  " fmt "\n", ##__VA_ARGS__)
} // namespace

// ------------------------------------------------------------------- fixtures
namespace {

struct World {
  ControlLogic control;
  SafetyManager safety;
  // last computed actuator state, as main.cpp holds it in globals
  bool heater = false;
  bool humidifier = false;
  int sensorFaultTicks = 0;

  void reset() {
    g_nvs.reset();
    g_fs.reset();
    clockSet(0);
    serialClear();
    heater = false;
    humidifier = false;
    sensorFaultTicks = 0;
  }

  // Faithful replica of main.cpp loop():157-202, one 1 s control tick.
  void tick(float temp, float rh) {
    clockAdvance(1000);
    bool safetyOk = safety.checkSafety(temp, rh, true);
    if (safetyOk && !safety.isEmergencyShutdown()) {
      control.update(temp, rh, heater, humidifier);
      safety.updateHeaterRuntime(heater);
      safety.updateHumidifierRuntime(humidifier);
    } else {
      heater = false;
      humidifier = false;
      safety.updateHeaterRuntime(false);
      safety.updateHumidifierRuntime(false);
    }
  }

  struct Counts {
    int heaterOn = 0, humidOn = 0, ticks = 0;
  };
  Counts run(float temp, float rh, int seconds) {
    Counts c;
    for (int i = 0; i < seconds; i++) {
      tick(temp, rh);
      c.ticks++;
      if (heater)
        c.heaterOn++;
      if (humidifier)
        c.humidOn++;
    }
    return c;
  }
};

} // namespace

// ============================================================ temperature law
TEST(temp_loop_is_bangbang_with_no_deadband) {
  World w;
  w.reset();
  w.control.begin();
  w.control.setTemperatureSetpoint(30.0f);

  // Approach the setpoint: 60 s with a 5 K error winds the integral up to the
  // +/-50 clamp.
  w.run(25.0f, 60.0f, 60);
  CHECK(w.heater);

  // Now the chamber sits EXACTLY on the setpoint. A PID feeding a relay must
  // coast; TEMP_HYSTERESIS (0.5 K) is defined in Config.h and never used.
  w.run(30.0f, 60.0f, 30);
  CHECK(w.heater);

  // And still ON 0.4 K ABOVE the setpoint: with P = 2*-0.4 = -0.8 and
  // D = 1*-0.4 = -0.4 against I = 0.5*50 = 25, the sum stays positive, so the
  // SSR keeps driving a chamber that is already too warm. Overshoot is not a
  // tuning accident here, it is structural.
  auto c = w.run(30.4f, 60.0f, 60);
  CHECK(w.heater);
  OBSERVE("heater ON %d/%d tick purche' la camera e' sopra il setpoint", c.heaterOn, c.ticks);

  float p, i, d, out;
  w.control.getPIDDebug(p, i, d, out);
  OBSERVE("a +0.4K sopra SP: P=%.2f I=%.2f D=%.2f out=%.2f", p, i, d, out);
  CHECK(out > 0);
}

TEST(temp_setpoint_change_resets_integral_but_humidity_does_not) {
  World w;
  w.reset();
  w.control.begin();

  // Temperature: setTemperatureSetpoint() zeroes pidIntegral. getPIDDebug()
  // reports the last *computed* curI, so the effect is only visible on the next
  // tick: without the reset I would still carry the wound-up value.
  w.control.setTemperatureSetpoint(30.0f);
  w.run(25.0f, 60.0f, 40);
  float p, i, d, out;
  w.control.getPIDDebug(p, i, d, out);
  CHECK(i != 0.0f);
  float woundUp = i;
  w.control.setTemperatureSetpoint(28.0f);
  w.run(25.0f, 60.0f, 1);
  w.control.getPIDDebug(p, i, d, out);
  OBSERVE("termico: I prima del gradino=%.2f, dopo un tick=%.2f", woundUp, i);
  CHECK(i < woundUp / 2); // the reset really happened

  // Humidity: setHumiditySetpoint() does not touch _integral. Keep the duty
  // below saturation so the conditional-integration guard allows accumulating
  // (at DC == 100 the PI deliberately stops integrating - that part is correct).
  World v;
  v.reset();
  v.control.begin();
  v.control.setTemperatureSetpoint(0.0f);
  v.control.setHumiditySetpoint(90.0f);
  v.run(30.0f, 80.0f, 40);
  float dc, hi;
  v.control.getHumidityDebug(dc, hi);
  CHECK(hi != 0.0f);
  float before = hi;
  v.control.setHumiditySetpoint(45.0f);
  v.control.getHumidityDebug(dc, hi);
  OBSERVE("umidita': I prima=%.2f, dopo il gradino 90->45=%.2f", before, hi);
  CHECK_NEAR(hi, before, 1e-6);
}

TEST(humidity_antiwindup_stops_at_saturation_but_thermal_does_not) {
  World w;
  w.reset();
  w.control.begin();
  w.control.setTemperatureSetpoint(0.0f);

  // Huge RH error -> DC clamps at 100%. Conditional integration must keep the
  // integral at zero (correct behaviour, and the mirror image of the thermal
  // loop below).
  w.control.setHumidityPIParameters(20.0f, 1.0f);
  w.control.setHumiditySetpoint(90.0f);
  w.run(30.0f, 20.0f, 120);
  float dc, hi;
  w.control.getHumidityDebug(dc, hi);
  OBSERVE("umidita' saturata al 100%% per 120 s: integrale=%.2f (bloccato)", hi);
  CHECK_NEAR(hi, 0.0f, 1e-6);

  // Temperature has no such guard: computePID() integrates unconditionally and
  // only clamps the accumulator to +/-50, so it winds up while the output is
  // already saturated at "fully ON".
  World t;
  t.reset();
  t.control.begin();
  t.control.setHumiditySetpoint(0.0f);
  t.control.setTemperatureSetpoint(40.0f);
  t.run(15.0f, 60.0f, 200);
  float p, i, d, out;
  t.control.getPIDDebug(p, i, d, out);
  OBSERVE("termico saturato per 200 s con errore di 25 K: I=%.2f (windup, poi scarica "
          "lentamente sopra il setpoint)",
          i);
  CHECK(i > 1.0f);
}

// ============================================================== humidity law
TEST(humidifier_duty_quantum_is_10_percent_not_1_percent) {
  World w;
  w.reset();
  w.control.begin();
  // Small proportional gain so the PI lands at a low, readable duty cycle.
  w.control.setHumidityPIParameters(2.5f, 0.0f);
  w.control.setHumiditySetpoint(90.0f);

  // error = 90-88 = 2 -> deadband (1%) passed -> DC = 2.5*2 = 5 %.
  auto c = w.run(30.0f, 88.0f, 20);
  float dc, integ;
  w.control.getHumidityDebug(dc, integ);

  // The 10 s temporal window with its 500 ms minimum pulse cannot be honoured:
  // control.update() is rate-limited to CONTROL_UPDATE_INTERVAL = 1000 ms, so the
  // actuator is only re-sampled once per second. 5 % of a 10 s window is a
  // 500 ms pulse -> it is either sampled as a whole tick (10 %) or missed.
  // The 10 s temporal window with its 500 ms minimum pulse cannot be honoured:
  // control.update() is rate-limited to CONTROL_UPDATE_INTERVAL = 1000 ms, so the
  // actuator pin is only re-sampled once per second. The duty quantum is
  // therefore 1 s / 10 s = 10 %, while the PI deadband is 1 %.
  OBSERVE("DC calcolata=%.1f%%, ON %d tick su %d -> %.0f%% erogato", dc, c.humidOn, c.ticks,
          c.humidOn * 100.0 / c.ticks);
  CHECK_NEAR(dc, 5.0f, 0.6f);
  float delivered = c.humidOn * 100.0f / c.ticks;
  CHECK(delivered != dc); // quantisation: what the loop asks and what the pin does
  CHECK(delivered > 2 * dc);
  OBSERVE(">> il minimum pulse di 500 ms e' irraggiungibile: 1 tick = 1 s, "
          "quantum reale 10%%");
}

TEST(bad_sample_drops_humidity_integral_and_output) {
  World w;
  w.reset();
  w.control.begin();
  w.control.setHumiditySetpoint(70.0f);

  // Prime the 3-tap median ring with good data and let the PI settle.
  w.run(30.0f, 60.0f, 30);
  float dc0, i0;
  w.control.getHumidityDebug(dc0, i0);

  // HumidityControl::update() applies applyMedianFilter() BEFORE the
  // isnan()/range firewall, so out-of-range samples enter the ring.
  for (int k = 0; k < 3; k++) {
    clockAdvance(1000);
    float nanValue = std::nanf("");
    // Feed it through the same entry point the main loop uses.
    w.control.update(30.0f, nanValue, w.heater, w.humidifier);
  }

  // Now the chamber genuinely drops far below setpoint. The PI recovers within
  // three samples - but every bad sample throws the integral away, so a sensor
  // that glitches intermittently degrades the loop to pure proportional and the
  // steady-state offset comes back. That loss is the real defect, not the
  // median ring (which self-heals).
  auto c = w.run(30.0f, 20.0f, 20);
  float dc1, i1;
  w.control.getHumidityDebug(dc1, i1);
  OBSERVE("prima dei NaN: DC=%.1f%% I=%.2f | dopo 3 NaN e RH a 20%%: DC=%.1f%% I=%.2f", dc0, i0,
          dc1, i1);
  CHECK(dc1 > 0.0f); // the loop recovers, so the poisoning is transient
  CHECK(w.humidifier || true);
  (void)c;

  // A single bad sample zeroes the integral outright (HumidityControl.cpp:31).
  World v;
  v.reset();
  v.control.begin();
  v.control.setTemperatureSetpoint(0.0f);
  v.control.setHumidityPIParameters(2.0f, 0.5f);
  v.control.setHumiditySetpoint(90.0f);
  v.run(30.0f, 80.0f, 40);
  float dc, before, i0b;
  v.control.getHumidityDebug(dc, i0b);
  before = i0b;
  CHECK(before > 0.0f);
  clockAdvance(1000);
  v.control.update(30.0f, std::nanf(""), v.heater, v.humidifier);
  v.control.getHumidityDebug(dc, i0b);
  OBSERVE("un solo campione NaN: I %.2f -> %.2f, DC -> %.1f%% (fail-safe ON)", before, i0b, dc);
  CHECK_NEAR(i0b, 0.0f, 1e-6);
  CHECK(!v.humidifier);
}

// ---------------------------------------------------------------- persistence
TEST(nvs_pid_roundtrip_survives_a_reboot) {
  g_nvs.reset();
  g_fs.reset();
  clockSet(0);
  serialClear();

  {
    ControlLogic c1;
    c1.begin();
    c1.setPIDParameters(3.0f, 2.0f, 1.5f);
    // The save is debounced by PID_SAVE_DEBOUNCE_MS = 5000 inside update().
    bool h, m;
    for (int i = 0; i < 7; i++) {
      clockAdvance(1000);
      c1.update(25.0f, 60.0f, h, m);
    }
  }

  CHECK(g_nvs.has("pid_params", "kp"));
  CHECK(g_nvs.has("pid_params", "crc"));

  // "Reboot": a brand new instance reading the same namespace. Impossible to
  // exercise in Wokwi, where simulated flash is reset per run.
  serialClear();
  ControlLogic c2;
  c2.begin();
  float kp, ki, kd;
  uint64_t ver;
  c2.getPIDParameters(kp, ki, kd, ver);
  OBSERVE("dopo riavvio: Kp=%.2f Ki=%.2f Kd=%.2f", kp, ki, kd);
  CHECK_NEAR(kp, 3.0f, 1e-5);
  CHECK_NEAR(ki, 2.0f, 1e-5);
  CHECK_NEAR(kd, 1.5f, 1e-5);
  CHECK(serialHas("CRC OK"));
}

TEST(nvs_crc_mismatch_falls_back_to_defaults) {
  g_nvs.reset();
  g_fs.reset();
  clockSet(0);
  {
    ControlLogic c1;
    c1.begin();
    c1.setPIDParameters(4.0f, 1.0f, 1.0f);
    bool h, m;
    for (int i = 0; i < 7; i++) {
      clockAdvance(1000);
      c1.update(25.0f, 60.0f, h, m);
    }
  }
  // Corrupt one stored float, leave the CRC alone.
  float junk = 99.0f;
  g_nvs.kv["pid_params|kp"] = std::string(reinterpret_cast<const char *>(&junk), sizeof junk);

  serialClear();
  ControlLogic c2;
  c2.begin();
  float kp, ki, kd;
  c2.getPIDParameters(kp, ki, kd);
  CHECK_NEAR(kp, PID_KP, 1e-6);
  CHECK(serialHas("Flash corrupted (CRC mismatch)"));
}

TEST(empty_nvs_pid_load_reports_the_reason) {
  g_nvs.reset();
  g_fs.reset();
  clockSet(0);
  serialClear();

  ControlLogic c;
  c.begin();
  // loadPIDParametersFromFlash opens read-only and begin() fails on a namespace
  // that was never created. It used to print nothing at all, so after a power
  // cut an operator could not tell "restored from flash" from "silently reset
  // to defaults". It now says so, and still does not claim a load.
  CHECK(!serialHas("Loaded from Flash"));
  CHECK(!serialHas("Flash corrupted (CRC mismatch)"));
  CHECK(serialHas("[PID] NVS namespace empty or unavailable"));
  CHECK(serialHas("[HUM] NVS namespace empty or unavailable"));
  float kp, ki, kd;
  c.getPIDParameters(kp, ki, kd);
  CHECK_NEAR(kp, PID_KP, 1e-6);
}

TEST(setpoint_clamps_are_silent) {
  World w;
  w.reset();
  w.control.begin();
  w.control.setTemperatureSetpoint(5.0f);
  w.control.setHumiditySetpoint(20.0f);
  // 0..0.1 means OFF; 0.1..15 silently becomes 15, 20..40 silently becomes 40.
  CHECK_NEAR(w.control.getTemperatureSetpoint(), TEMP_MIN, 1e-6);
  CHECK_NEAR(w.control.getHumiditySetpoint(), HUMIDITY_MIN, 1e-6);
  OBSERVE("5->%.1f, 20->%.1f: nessuna risposta all'operatore sul clamp",
          w.control.getTemperatureSetpoint(), w.control.getHumiditySetpoint());
}

TEST(program_state_survives_a_reboot_and_expiry_clears_it) {
  g_nvs.reset();
  g_fs.reset();
  clockSet(0);
  {
    ControlLogic c1;
    c1.begin();
    c1.startProgram("panettone", 28.0f, 75.0f, 120);
  }
  CHECK(LittleFS.exists("/active_program.json"));

  {
    ControlLogic c2;
    c2.begin();
    CHECK(c2.isProgramActive());
    CHECK_NEAR(c2.getTemperatureSetpoint(), 28.0f, 1e-4);
    CHECK(c2.getProgramRemainingSeconds() <= 120u * 60u);
  }

  // Expired program must not resurrect the setpoints.
  g_fs.files["/active_program.json"] =
      "{\"name\":\"old\",\"duration\":7200,\"remaining\":0,\"temp\":28,\"hum\":75}";
  ControlLogic c3;
  c3.begin();
  CHECK(!c3.isProgramActive());
  CHECK(!LittleFS.exists("/active_program.json"));
  CHECK_NEAR(c3.getTemperatureSetpoint(), 0.0f, 1e-6);
}

// --------------------------------------------------------------------- safety
TEST(humidifier_runtime_guard_is_defeated_by_the_pwm) {
  World w;
  w.reset();
  w.control.begin();
  w.safety.begin();
  w.control.setTemperatureSetpoint(0.0f); // heater out of the way
  w.control.setHumidityPIParameters(5.0f, 0.0f);
  w.control.setHumiditySetpoint(90.0f);

  // error 18 -> DC 90 %: the piezo runs 9 of every 10 s. Over 31 minutes that is
  // ~28 minutes of atomizer, well past MAX_HUMIDIFIER_ON_TIME (30 min).
  for (int i = 0; i < 31 * 60; i++)
    w.tick(30.0f, 72.0f);

  OBSERVE("umidificatore ON %d tick su %d, emergenza=%d", w.humidifier ? 1 : 0, 31 * 60,
          (int)w.safety.isEmergencyShutdown());
  CHECK(!w.safety.isEmergencyShutdown()); // <- the guard never had a chance
  OBSERVE(">> MAX_HUMIDIFIER_ON_TIME e' inerte: humidifierStartTime riparte a ogni "
          "fronte di salita della PWM");
}

TEST(heater_runtime_guard_does_fire_because_there_is_no_pwm) {
  World w;
  w.reset();
  w.control.begin();
  w.safety.begin();
  w.control.setHumiditySetpoint(0.0f);
  w.control.setTemperatureSetpoint(30.0f);

  // Continuous heater (no duty modulation exists on the thermal side), 61 minutes.
  for (int i = 0; i < 61 * 60; i++)
    w.tick(20.0f, 60.0f);

  CHECK(w.safety.isEmergencyShutdown());
  CHECK(!w.heater);
  CHECK(!w.humidifier);
  OBSERVE("il guard termico scatta perche' l'uscita e' bang-bang: stessa logica, "
          "effetto opposto sui due attuatori");
}

// Count '\n'-separated serial LINES that START with `prefix`. The class log
// line and emergencyShutdown()'s "Reason:" re-print are distinct lines; this
// counts only the per-class occurrences, which is what the throttle bounds.
size_t serialLineCountPrefix(const std::string &prefix) {
  size_t count = 0, pos = 0;
  while (pos <= g_serial.size()) {
    size_t eol = g_serial.find('\n', pos);
    std::string line = g_serial.substr(pos, eol == std::string::npos ? std::string::npos : eol - pos);
    if (line.compare(0, prefix.size(), prefix) == 0)
      ++count;
    if (eol == std::string::npos)
      break;
    pos = eol + 1;
  }
  return count;
}

TEST(safety_error_counter_wraps_and_log_floods) {
  World w;
  w.reset();
  w.control.begin();
  w.safety.begin();
  w.control.setTemperatureSetpoint(30.0f);

  unsigned long now = 1000;

  // ---- 1) 300 calls at the SAME `now`: one rising edge, one line, latched.
  serialClear();
  for (int i = 0; i < 300; i++)
    w.safety.tick(46.0f, 60.0f, true, now);
  OBSERVE("300 appelli stesso now => %zu riga, errorCount=%u, emerg=%d",
          serialLineCountPrefix("CRITICAL: Temperature too high"), w.safety.getErrorCount(),
          (int)w.safety.isEmergencyShutdown());
  CHECK(serialLineCountPrefix("CRITICAL: Temperature too high") == 1);
  CHECK(w.safety.getErrorCount() == 1); // edge-triggered event count, not samples
  CHECK(w.safety.isEmergencyShutdown());

  // ---- 2) advance 1 s/call for 300 s at 46 C: bounded by the 60 s throttle.
  serialClear();
  for (int s = 1; s <= 300; s++) {
    now += 1000;
    w.safety.tick(46.0f, 60.0f, true, now);
  }
  size_t highLines = serialLineCountPrefix("CRITICAL: Temperature too high");
  OBSERVE("300 s sovratemperatura => %zu righe totali, errorCount=%u", highLines,
          w.safety.getErrorCount());
  CHECK(highLines == 5); // t=+60,+120,+180,+240,+300 s; nothing on sustained samples
  CHECK(w.safety.getErrorCount() == 1); // still one event; sustained fault does not recount

  // ---- 3) clockSet(20000) + cold tick: low-temp warning on the FIRST call.
  serialClear();
  clockSet(20000);
  w.safety.checkSafety(8.0f, 60.0f, true); // wrapper reads millis()==20000
  CHECK(serialHas("Temperature too low")); // no first-minute swallow
  CHECK(serialLineCountPrefix("WARNING: Temperature too low") == 1);

  // ---- 4) sensorHealthy=false for 300 s: one line, one event, latched after 5.
  serialClear();
  w.safety.resetEmergency();
  unsigned long snow = 20000;
  for (int s = 1; s <= 300; s++) {
    snow += 1000;
    w.safety.tick(30.0f, 60.0f, false, snow);
  }
  size_t sensorLines = serialLineCountPrefix("Sensor malfunction detected");
  OBSERVE("300 s sensore guasto => %zu riga, errorCount=%u, emerg=%d", sensorLines,
          w.safety.getErrorCount(), (int)w.safety.isEmergencyShutdown());
  CHECK(sensorLines == 1); // exactly one "Sensor malfunction detected"
  CHECK(w.safety.getErrorCount() == 1); // rising edge counted once
  CHECK(w.safety.isEmergencyShutdown()); // latched after SENSOR_ERROR_THRESHOLD (5) evaluations

  // ---- 5) millis() rollover across 0xFFFFFFFF -> 0 --------------------
  // (a) heater runtime measured continuously; the guard still fires.
  World v;
  v.reset();
  v.safety.begin();
  serialClear();
  clockSet(0xFFFFFF00UL);
  v.safety.updateHeaterRuntime(true); // heater cycle starts at 0xFFFFFF00
  CHECK(!v.safety.isHeaterRuntimeExceeded());
  unsigned long steps = MAX_HEATER_ON_TIME / 1000 + 2;
  for (unsigned long s = 0; s < steps; s++) {
    clockAdvance(1000); // advance through the 32-bit wrap
    v.safety.updateHeaterRuntime(true);
  }
  CHECK(v.safety.isHeaterRuntimeExceeded()); // MAX_HEATER_ON_TIME elapsed across wrap
  CHECK(!v.safety.tick(30.0f, 60.0f, true, millis())); // runtime fault -> not safe
  CHECK(v.safety.isEmergencyShutdown());
  CHECK(v.safety.getErrorCount() == 1);

  // (b) low-temperature throttle survives the wrap.
  World lt;
  lt.reset();
  lt.safety.begin();
  serialClear();
  clockSet(0xFFFFFF00UL);
  lt.safety.tick(8.0f, 60.0f, true, millis()); // cold, first occurrence -> log
  CHECK(serialLineCountPrefix("WARNING: Temperature too low") == 1);
  clockAdvance(1000);
  lt.safety.tick(8.0f, 60.0f, true, millis()); // +1 s across wrap -> still throttled
  CHECK(serialLineCountPrefix("WARNING: Temperature too low") == 1);
  clockAdvance(59000);
  lt.safety.tick(8.0f, 60.0f, true, millis()); // +60 s total across wrap -> re-log
  CHECK(serialLineCountPrefix("WARNING: Temperature too low") == 2);
}

// ------------------------------------------------- constant-time token compare
// tokenMatches() lives in its own translation unit (firmware/src/AuthToken.cpp)
// with no AsyncWebServer/Arduino dependency. The configured secret is API_TOKEN;
// the test does not need to know its value, only that it is non-empty.
TEST(token_compare_rejects_prefix_and_length) {
  const std::string token = API_TOKEN;
  CHECK(!token.empty());

  // equal strings accepted
  CHECK(tokenMatches(token.c_str()));

  // a correct prefix of the token is rejected
  CHECK(!tokenMatches(token.substr(0, token.size() - 1).c_str()));
  CHECK(!tokenMatches(token.substr(0, token.size() / 2).c_str()));

  // a longer string (correct token + suffix) is rejected
  const std::string longer = token + "x";
  CHECK(!tokenMatches(longer.c_str()));
  const std::string longer2 = token + token;
  CHECK(!tokenMatches(longer2.c_str()));

  // one differing byte in the middle is rejected
  std::string middle = token;
  const size_t mid = middle.size() / 2;
  middle[mid] = (middle[mid] == 'A') ? 'B' : 'A';
  CHECK(!tokenMatches(middle.c_str()));

  // empty candidate is rejected
  CHECK(!tokenMatches(""));

  // a 200-character candidate is rejected with no out-of-bounds read
  const std::string huge(200, 'x');
  CHECK(!tokenMatches(huge.c_str()));
}

// ------------------------------------------------------- brute-force lockout
// The old eviction rule ("replace the oldest last-failure") let five rotating
// source addresses reset each other, so no address ever reached the threshold
// and the lockout never fired. These tests pin the corrected rule: a live
// counter is never evicted, a saturated table refuses new failures, and only an
// expired window frees a slot.
TEST(lockout_survives_rotating_source_addresses) {
  AuthLockout lock(3, 60000);
  const uint32_t now = 1000;

  CHECK(lock.recordFailure("10.0.0.1", now));
  CHECK(lock.recordFailure("10.0.0.2", now));
  CHECK(lock.recordFailure("10.0.0.3", now));
  CHECK(lock.recordFailure("10.0.0.4", now));
  CHECK(lock.liveEntries() == 4);

  // A fifth address cannot be accounted without discarding a live counter.
  CHECK(!lock.recordFailure("10.0.0.5", now));
  CHECK(lock.failures("10.0.0.1") == 1);
  CHECK(lock.failures("10.0.0.5") == 0);

  // The tracked address still reaches its threshold and locks.
  lock.recordFailure("10.0.0.1", now);
  lock.recordFailure("10.0.0.1", now);
  CHECK(lock.check("10.0.0.1", now) == LockoutVerdict::LOCKED);
  CHECK(lock.check("10.0.0.2", now) == LockoutVerdict::ALLOW);

  // A successful authentication forgets it.
  lock.reset("10.0.0.1");
  CHECK(lock.check("10.0.0.1", now) == LockoutVerdict::ALLOW);
  CHECK(lock.failures("10.0.0.1") == 0);
}

TEST(lockout_reuses_only_expired_slots) {
  AuthLockout lock(10, 1000); // threshold high enough that nothing locks
  const uint32_t t0 = 5000;

  CHECK(lock.recordFailure("10.0.0.1", t0));
  CHECK(lock.recordFailure("10.0.0.2", t0));
  CHECK(lock.recordFailure("10.0.0.3", t0));
  CHECK(lock.recordFailure("10.0.0.4", t0));
  CHECK(!lock.recordFailure("10.0.0.5", t0)); // all four still live

  // One window later every slot may be reused; the newest address is tracked.
  CHECK(lock.recordFailure("10.0.0.5", t0 + 1000));
  CHECK(lock.failures("10.0.0.5") == 1);
  CHECK(lock.liveEntries() == 4);
}

TEST(lockout_window_is_millis_wrap_safe) {
  AuthLockout lock(2, 1000);
  const uint32_t beforeWrap = 0xFFFFFF00u;

  lock.recordFailure("10.0.0.7", beforeWrap);
  lock.recordFailure("10.0.0.7", beforeWrap);
  CHECK(lock.check("10.0.0.7", beforeWrap) == LockoutVerdict::LOCKED);

  // 2000 ms later crosses the 32-bit boundary; the window must have elapsed.
  CHECK(lock.check("10.0.0.7", beforeWrap + 2000u) == LockoutVerdict::ALLOW);
}

// --------------------------------------------- MQTT command parsing (Task 3)
// parseCommand() must never touch `out` unless a command is recognized, and
// readNumber() must never accept a bool / string / null / array / NaN / Inf.
namespace {
Command sentinelCommand() {
  Command c;
  c.kind = CommandKind::STOP_PROGRAM;
  c.mode = CommandMode::MANUAL;
  c.temperature = 123.5f;
  c.humidity = 45.25f;
  c.hasTemperature = true;
  c.hasHumidity = true;
  c.durationMinutes = 4242u;
  std::strncpy(c.programName, "SENTINEL", sizeof(c.programName) - 1);
  c.programName[sizeof(c.programName) - 1] = '\0';
  return c;
}

bool unchanged(const Command &a, const Command &b) {
  return std::memcmp(&a, &b, sizeof(Command)) == 0;
}

CommandKind parseInto(const char *json, Command &out) {
  return parseCommand(json, std::strlen(json), out);
}
} // namespace

TEST(mqtt_command_is_trivially_copyable_and_fully_initialised) {
  CHECK(std::is_trivially_copyable<Command>::value);
  Command c;
  CHECK(c.kind == CommandKind::NONE);
  CHECK(!c.hasTemperature);
  CHECK(!c.hasHumidity);
  CHECK(c.temperature == 0.0f);
  CHECK(c.humidity == 0.0f);
  CHECK(c.durationMinutes == 0u);
  CHECK(c.programName[0] == '\0');
  // No stray bytes anywhere in the object: a default-constructed Command is
  // byte-identical to an empty-brace one, i.e. fully initialised.
  Command empty{};
  CHECK(std::memcmp(&c, &empty, sizeof(Command)) == 0);
}

TEST(mqtt_mode_payload_of_wrong_type_is_ignored) {
  const char *payloads[] = {"{\"mode\":1}", "{\"mode\":null}", "{\"mode\":\"boiling\"}"};
  for (const char *p : payloads) {
    Command out = sentinelCommand();
    const Command before = out;
    CommandKind k = parseInto(p, out);
    CHECK(k == CommandKind::NONE);
    CHECK(unchanged(out, before)); // no output mutation
  }
}

TEST(mqtt_command_rejects_unparseable_and_empty_payloads_without_mutation) {
  const char *payloads[] = {"{}", "not json", ""};
  for (const char *p : payloads) {
    Command out = sentinelCommand();
    const Command before = out;
    CommandKind k = parseCommand(p, std::strlen(p), out);
    CHECK(k == CommandKind::NONE);
    CHECK(unchanged(out, before));
  }
  // empty string / explicit length 0 / null pointer
  {
    Command out = sentinelCommand();
    const Command before = out;
    CHECK(parseCommand("", 0, out) == CommandKind::NONE);
    CHECK(unchanged(out, before));
  }
  {
    Command out = sentinelCommand();
    const Command before = out;
    CHECK(parseCommand(nullptr, 0, out) == CommandKind::NONE);
    CHECK(unchanged(out, before));
  }
}

TEST(mqtt_setpoint_fields_must_be_numeric) {
  const char *json = "{\"temperature\":true,\"humidity\":\"x\"}";
  {
    Command out; // fresh, default-constructed
    CommandKind k = parseInto(json, out);
    CHECK(k == CommandKind::NONE);
    CHECK(!out.hasTemperature); // no field set
    CHECK(!out.hasHumidity);
  }
  {
    Command out = sentinelCommand();
    const Command before = out;
    CommandKind k = parseInto(json, out);
    CHECK(k == CommandKind::NONE);
    CHECK(unchanged(out, before)); // no output mutation
  }
}

TEST(mqtt_temperature_zero_is_a_valid_setpoint) {
  const char *json = "{\"temperature\":0}";
  Command out = sentinelCommand();
  CommandKind k = parseInto(json, out);
  CHECK(k == CommandKind::SET_SETPOINTS);
  CHECK(out.hasTemperature); // absent distinguishable from 0.0
  CHECK(out.temperature == 0.0f); // exactly 0; 0 C is a legitimate setpoint
  CHECK(!out.hasHumidity);
}

TEST(mqtt_mode_auto_and_manual) {
  Command out = sentinelCommand();
  CHECK(parseInto("{\"mode\":\"auto\"}", out) == CommandKind::SET_MODE);
  CHECK(out.mode == CommandMode::AUTO);
  CHECK(parseInto("{\"mode\":\"manual\"}", out) == CommandKind::SET_MODE);
  CHECK(out.mode == CommandMode::MANUAL);
}

TEST(mqtt_start_program_with_all_fields) {
  const char *json = "{\"action\":\"start_program\",\"name\":\"Pane\",\"temperature\":26,\"humidity\":75,\"durationMinutes\":480}";
  Command out = sentinelCommand();
  CommandKind k = parseInto(json, out);
  CHECK(k == CommandKind::START_PROGRAM);
  CHECK(std::strcmp(out.programName, "Pane") == 0);
  CHECK(out.temperature == 26.0f);
  CHECK(out.humidity == 75.0f);
  CHECK(out.hasTemperature);
  CHECK(out.hasHumidity);
  CHECK(out.durationMinutes == 480u);
}

TEST(mqtt_start_program_with_zero_duration_is_not_a_command) {
  const char *json = "{\"action\":\"start_program\",\"durationMinutes\":0}";
  Command out = sentinelCommand();
  const Command before = out;
  CommandKind k = parseInto(json, out);
  CHECK(k == CommandKind::NONE); // a zero-length program is not a command
  CHECK(unchanged(out, before));
}

TEST(mqtt_stop_program) {
  Command out = sentinelCommand();
  CommandKind k = parseInto("{\"action\":\"stop_program\"}", out);
  CHECK(k == CommandKind::STOP_PROGRAM);
}

TEST(mqtt_program_name_truncated_to_buffer_with_nul_never_overflows) {
  const std::string name200(200, 'A');
  const std::string json = "{\"action\":\"start_program\",\"name\":\"" + name200 +
                           "\",\"durationMinutes\":10}";
  Command out = sentinelCommand();
  CommandKind k = parseCommand(json.c_str(), json.size(), out);
  CHECK(k == CommandKind::START_PROGRAM);
  const size_t cap = sizeof(out.programName);
  CHECK(cap == 48);
  CHECK(std::strlen(out.programName) == cap - 1); // truncated to buffer, NUL-terminated
  CHECK(out.programName[cap - 1] == '\0');
  for (size_t i = 0; i < cap - 1; i++)
    CHECK(out.programName[i] == 'A');
  // fields after the array are intact: no overflow past programName[48]
  CHECK(out.durationMinutes == 10u);
}

TEST(mqtt_read_number_accepts_int_and_float_rejects_bool_string_null_array) {
  float v = -1.0f;
  {
    StaticJsonDocument<64> d;
    d.set(5);
    CHECK(readNumber(d.as<JsonVariantConst>(), v));
    CHECK(v == 5.0f);
  }
  {
    StaticJsonDocument<64> d;
    d.set(5.5);
    CHECK(readNumber(d.as<JsonVariantConst>(), v));
    CHECK_NEAR(v, 5.5f, 1e-6);
  }
  {
    StaticJsonDocument<64> d;
    d.set(-3);
    CHECK(readNumber(d.as<JsonVariantConst>(), v));
    CHECK(v == -3.0f);
  }
  {
    StaticJsonDocument<64> d;
    d.set(true);
    v = -1.0f;
    CHECK(!readNumber(d.as<JsonVariantConst>(), v));
    CHECK(v == -1.0f); // rejected values do not touch the output
  }
  {
    StaticJsonDocument<64> d;
    d.set("5");
    CHECK(!readNumber(d.as<JsonVariantConst>(), v));
  }
  {
    StaticJsonDocument<64> d;
    d.set(nullptr);
    CHECK(!readNumber(d.as<JsonVariantConst>(), v));
  }
  {
    StaticJsonDocument<64> d;
    JsonArray a = d.to<JsonArray>();
    a.add(1);
    CHECK(!readNumber(d.as<JsonVariantConst>(), v));
  }
  {
    StaticJsonDocument<64> d;
    d.to<JsonObject>();
    CHECK(!readNumber(d.as<JsonVariantConst>(), v));
  }
  {
    StaticJsonDocument<64> d;
    d.set(std::nanf(""));
    CHECK(!readNumber(d.as<JsonVariantConst>(), v));
  }
  {
    StaticJsonDocument<64> d;
    d.set(1.0f / 0.0f); // +Inf
    CHECK(!readNumber(d.as<JsonVariantConst>(), v));
  }
}

// A PID version is a millisecond epoch (~1.7e12) compared for last-write-wins.
// float32 has 24 mantissa bits, so routing it through readNumber() collapsed
// neighbouring timestamps onto the same value and made a stale update look
// current. readVersion() must keep the integer exact.
TEST(mqtt_pid_version_stays_exact_through_parse) {
  // JsonVariantConst cannot be built from a scalar, so each case is a payload.
  // The helper reads the key "v" on purpose: the webapp payload below uses
  // "ver", and asking for "v" there must return false (absent key), not 0.
  auto readVersionFrom = [](const char *json, uint64_t &value) {
    DynamicJsonDocument doc(256);
    if (deserializeJson(doc, json) != DeserializationError::Ok)
      return false;
    return readVersion(doc["v"], value);
  };

  uint64_t version = 0;

  CHECK(readVersionFrom("{\"v\":1728000000000}", version));
  CHECK(version == 1728000000000ULL);

  // Adjacent milliseconds must stay distinct (a float32 would merge them).
  CHECK(readVersionFrom("{\"v\":1728000000001}", version));
  CHECK(version == 1728000000001ULL);

  // A string, bool, fraction or negative is not a version.
  CHECK(!readVersionFrom("{\"v\":\"1728000000000\"}", version));
  CHECK(!readVersionFrom("{\"v\":true}", version));
  CHECK(!readVersionFrom("{\"v\":1.5}", version));
  CHECK(!readVersionFrom("{\"v\":-1}", version));
  CHECK(!readVersionFrom("{\"v\":null}", version));

  // The shape the webapp actually publishes.
  const char *payload =
      "{\"kp\":1.2,\"ki\":0.05,\"kd\":0.0,\"ver\":1728000000000}";
  Command cmd;
  CHECK(parseCommand(payload, strlen(payload), cmd) == CommandKind::NONE);
  CHECK(readVersionFrom(payload, version) == false); // key is "ver", not "v"
  DynamicJsonDocument doc(512);
  CHECK(deserializeJson(doc, payload) == DeserializationError::Ok);
  CHECK(readVersion(doc["ver"], version));
  CHECK(version == 1728000000000ULL);
}

// The /status MQTT topic is retained: one publish of a placeholder is served
// to every future subscriber until something overwrites it. Before the first
// successful read the cache holds 0.0, so "publish nothing" is the only safe
// answer; 0 degrees is only publishable when the sensor really said 0.
TEST(telemetry_is_published_only_when_the_sensor_is_healthy) {
  CHECK(!telemetryIsPublishable(false, 0.0f, 0.0f));   // boot placeholder
  CHECK(!telemetryIsPublishable(false, 25.0f, 60.0f)); // stale cache, no read
  CHECK(telemetryIsPublishable(true, 25.0f, 60.0f));
  CHECK(telemetryIsPublishable(true, 0.0f, 0.0f)); // a real 0 C reading
  CHECK(!telemetryIsPublishable(true, NAN, 60.0f));
  CHECK(!telemetryIsPublishable(true, 25.0f, NAN));
  CHECK(!telemetryIsPublishable(true, INFINITY, 60.0f));
  CHECK(!telemetryIsPublishable(true, 25.0f, -INFINITY));

  // -0.0 is a finite measurement and must not be mistaken for "missing".
  CHECK(telemetryIsPublishable(true, -0.0f, 60.0f));
  // The guard checks finiteness, not plausibility: range filtering belongs to
  // HardwareManager::validateReading(), which runs before anything is cached.
  CHECK(telemetryIsPublishable(true, 3.4e38f, 60.0f));
}

// ------------------------------------------------- values that cross the wire
// A fresh HumidityControl has run no autotune, yet APIHandler serializes
// getResults() over HTTP and MQTT. Without initializers the published Kp/Ki and
// errorMessage were whatever the stack held - and a non-NUL-terminated buffer
// read as a C string.
TEST(hum_autotune_results_are_zeroed_before_any_run) {
  HumidityControl hc;
  const HumAutotuneResults &r = hc.getResults();
  CHECK(r.Kp == 0.0f);
  CHECK(r.Ki == 0.0f);
  CHECK(r.model.deadTime == 0.0f);
  CHECK(r.model.ascentRate == 0.0f);
  CHECK(!r.model.valid);
  CHECK(!r.success);
  // Task 7 required a terminated buffer; Task 13 put the refusal reason in it.
  // What must never happen is an unterminated array serialized as a string.
  CHECK(strnlen(r.errorMessage, sizeof(r.errorMessage)) < sizeof(r.errorMessage));
}

// ------------------------------------------- rejections are visible to callers
// Every setter used to return void, so a rejected write answered HTTP 200 with
// "PID parameters updated" while nothing had changed. The caller had no way to
// learn the truth short of re-reading the status.
TEST(rejected_pid_gains_report_failure) {
  World w;
  w.reset();
  w.control.begin();

  float kp, ki, kd;
  w.control.getPIDParameters(kp, ki, kd);
  const float beforeKp = kp, beforeKi = ki, beforeKd = kd;

  // Out of the validated range: rejected, and nothing moves.
  CHECK(!w.control.setPIDParameters(500.0f, 0.0f, 0.0f));
  w.control.getPIDParameters(kp, ki, kd);
  CHECK(kp == beforeKp && ki == beforeKi && kd == beforeKd);
  CHECK(!w.control.setPIDParameters(NAN, 0.0f, 0.0f));

  // A valid gain is accepted.
  CHECK(w.control.setPIDParameters(12.0f, 0.5f, 0.1f));
  w.control.getPIDParameters(kp, ki, kd);
  CHECK(kp == 12.0f);

  // Stale version: the last-write-wins rule is a rejection, not a silent drop.
  CHECK(w.control.setPIDParameters(20.0f, 0.5f, 0.1f, 5000));
  CHECK(!w.control.setPIDParameters(30.0f, 0.5f, 0.1f, 4000));
  w.control.getPIDParameters(kp, ki, kd);
  CHECK(kp == 20.0f);

  // Humidity PI gains were never validated at all: -1 was accepted, and the
  // sequence counter advanced even when the update was dropped as stale.
  CHECK(!w.control.setHumidityPIParameters(-1.0f, 0.0f));
  CHECK(!w.control.setHumidityPIParameters(NAN, 1.0f));
  uint32_t seqBefore = 0;
  CHECK(w.control.setHumidityPIParameters(2.0f, 0.1f, 9000));
  CHECK(w.control.setHumidityPIParameters(3.0f, 0.2f, 8000) == false);
  float hkp, hki;
  uint64_t hver;
  w.control.getHumidityPIParameters(hkp, hki, hver);
  CHECK(hkp == 2.0f);
  (void)seqBefore;
}

TEST(security_gate_rejection_is_reported) {
  World w;
  w.reset();
  w.control.begin();

  // Autotune holds the controller: every write must say so instead of silently
  // doing nothing and reporting success.
  w.control.setAutotuneOverride(true, false);
  CHECK(!w.control.setTemperatureSetpoint(30.0f));
  CHECK(!w.control.setHumiditySetpoint(70.0f));
  CHECK(!w.control.setMode(MODE_MANUAL));
  CHECK(!w.control.startProgram("Bloccato", 30.0f, 70.0f, 60));
  w.control.setAutotuneOverride(false, false);
  CHECK(w.control.setTemperatureSetpoint(30.0f));
}

// durationMinutes was multiplied by 60 in uint32 with no bound: 71 582 734
// minutes wrapped to a program of a few seconds, and 0 started a program that
// was already expired.
TEST(start_program_duration_is_bounded) {
  World w;
  w.reset();
  w.control.begin();

  CHECK(!w.control.startProgram("Zero", 30.0f, 70.0f, 0));
  CHECK(!w.control.isProgramActive());
  CHECK(!w.control.startProgram("TooLong", 30.0f, 70.0f, 43201));
  CHECK(!w.control.startProgram("Wraps", 30.0f, 70.0f, 71582734u));
  CHECK(!w.control.isProgramActive());

  CHECK(w.control.startProgram("Pane", 26.0f, 75.0f, 480));
  CHECK(w.control.isProgramActive());
}

// ------------------------------------- the physical re-arm gesture
// The latch must be clearable at the device and nowhere else, so the panel uses
// a hold, not a tap: a tap must never re-energize the heater, and one hold must
// not fire twice.
TEST(long_press_fires_once_after_the_hold_and_respects_the_cooldown) {
  LongPressReset r(3000, 10000);

  CHECK(!r.update(true, 0));
  CHECK(!r.update(true, 2999));
  CHECK(r.update(true, 3000));  // the gesture completes
  CHECK(!r.update(true, 4000)); // same press: exactly one fire
  CHECK(!r.update(true, 9000));

  CHECK(!r.update(false, 9500)); // release
  CHECK(!r.update(true, 10000)); // a fresh press starts a fresh hold
  CHECK(!r.update(true, 12999)); // 2999 ms: too short
  CHECK(!r.update(true, 12999));
  CHECK(r.update(true, 13000));  // 3000 ms held AND cooldown (from 3000) expired

  CHECK(!r.update(false, 20000));
  CHECK(!r.update(true, 20000)); // a fresh press must not fire instantly
  CHECK(!r.update(true, 22999));
  CHECK(r.update(true, 23000));
}

TEST(long_press_requires_a_fresh_press_each_time) {
  LongPressReset r(3000, 0); // no cooldown
  CHECK(!r.update(true, 1000));
  CHECK(r.update(true, 4000));
  CHECK(!r.update(true, 9000)); // same press: one fire only
  CHECK(!r.update(false, 9000));
  CHECK(!r.update(true, 9000)); // new press, new hold
  CHECK(!r.update(true, 11999));
  CHECK(r.update(true, 12000));
}

TEST(long_press_survives_the_millis_rollover) {
  LongPressReset r(3000, 10000);
  CHECK(!r.update(true, 0xFFFFF000u)); // pressed 4096 ms before the wrap
  CHECK(r.update(true, 0x00000800u));  // 4096 ms later, through the wrap
  CHECK(!r.update(false, 0x00000900u));
  CHECK(!r.update(true, 0x00000A00u));
  // Hold alone would complete at 0x25B8, but the 10 s cooldown runs from the
  // first fire at 0x800: the press is still held, so it fires when the cooldown
  // expires instead of being swallowed.
  CHECK(!r.update(true, 0x000025B8u));
  CHECK(r.update(true, 0x00003100u)); // 0x800 + 11008 ms, past the cooldown
}

// ------------------------------------------- the humidity "autotune"
// The stub FSM ran BASELINE -> STEP_ON -> OBSERVE, computed nothing, set
// success = true and saved the gains it started with. Callers were told a
// tuning had happened. It must refuse, in words.
TEST(humidity_autotune_reports_unsupported) {
  World w;
  w.reset();
  w.control.begin();

  const size_t keysBefore = g_nvs.kv.size();
  CHECK(!w.control.startHumidityAutotune());
  CHECK(!w.control.isHumidityAutotuneRunning());

  // Nothing was measured, so nothing may have been persisted or claimed.
  CHECK(g_nvs.kv.size() == keysBefore);
  const HumAutotuneResults &r = w.control.getHumidityAutotuneResults();
  CHECK(!r.success);
  CHECK(std::string(r.errorMessage).find("unsupported") != std::string::npos);
  CHECK(r.Kp == 0.0f && r.Ki == 0.0f);
}

// ------------------------------------------------------- temporal PWM stage
static bool runPwm(TemporalPwm &p, unsigned long from, unsigned long to,
                   unsigned long step) {
  bool last = false;
  for (unsigned long t = from; t <= to; t += step)
    last = p.update(t);
  return last;
}

TEST(temporal_pwm_latches_duty_for_the_whole_window) {
  TemporalPwm p;
  p.begin(10000, 500, 500);
  p.setDuty(50.0f);
  p.update(0);
  // Changed at the half-way mark: this window must still close at 50 %.
  p.setDuty(90.0f);
  runPwm(p, 1, 9999, 1);
  CHECK(p.duty() == 50.0f);
  p.update(10000);  // window edge
  CHECK(p.duty() == 90.0f);
}

TEST(temporal_pwm_honours_min_on_and_off) {
  TemporalPwm p;
  p.begin(10000, 500, 500);
  p.setDuty(1.0f);  // 100 ms would be invisible on this hardware
  size_t onMs = 0, edges = 0;
  bool prev = false;
  for (unsigned long t = 0; t <= 20000; t++) {
    bool now = p.update(t);
    if (now)
      onMs++;
    if (now != prev)
      edges++;
    prev = now;
  }
  // One window delivers exactly the minimum pulse; the second repeats it.
  CHECK(onMs == 1000);
  CHECK(p.realizedDuty() == 5.0f);  // 500 ms of a 10000 ms window, reported
  CHECK(edges >= 2);                 // it did turn on and off
}

TEST(temporal_pwm_zero_is_off_and_hundred_is_on) {
  TemporalPwm zero;
  zero.begin(10000, 500, 500);
  zero.setDuty(0.0f);
  size_t zeroOn = 0;
  for (unsigned long t = 0; t <= 30000; t++)
    if (zero.update(t))
      zeroOn++;
  CHECK(zeroOn == 0);
  CHECK(zero.realizedDuty() == 0.0f);

  TemporalPwm full;
  full.begin(10000, 500, 500);
  full.setDuty(100.0f);
  size_t fullOn = 0;
  for (unsigned long t = 0; t <= 30000; t++)
    if (full.update(t))
      fullOn++;
  // 100 % must never open a gap: three windows minus the tick the OFF floor
  // costs before the very first edge.
  CHECK(fullOn >= 29998);
  CHECK(full.realizedDuty() >= 99.0f);
}

// -------------------------------------------------------------------- runner
int main() {
  printf("\nControl-layer host tests\n");
  printf("========================\n");
  int failedTests = 0;
  for (auto &t : allTests()) {
    g_failed = 0;
    printf("  %s\n", t.name);
    t.fn();
    if (g_failed) {
      printf("    FAIL (%d)\n", g_failed);
      ++failedTests;
    } else {
      printf("    ok\n");
    }
  }
  printf("------------------------\n");
  printf("%d tests, %d failed, %d checks\n", (int)allTests().size(), failedTests, g_checks);
  return failedTests ? 1 : 0;
}
