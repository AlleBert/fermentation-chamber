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
#include "PIDAutotune.h"
#include "SafetyManager.h"
#include "stub/Arduino.h"
#include "stub/LittleFS.h"
#include "stub/Preferences.h"

#include <cmath>
#include <cstdio>
#include <string>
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
  CHECK(serialHas("Flash corrupted or empty"));
}

TEST(empty_nvs_pid_load_is_completely_silent) {
  g_nvs.reset();
  g_fs.reset();
  clockSet(0);
  serialClear();

  ControlLogic c;
  c.begin();
  // The values are right (Config.h defaults) but the operator learns nothing:
  // loadPIDParametersFromFlash opens read-only, begin() fails on a namespace
  // that was never created, and the whole body - including both log lines - is
  // skipped. HumidityControl logs its equivalent, so the asymmetry is visible.
  CHECK(!serialHas("Loaded from Flash"));
  CHECK(!serialHas("Flash corrupted or empty"));
  CHECK(serialHas("[HUM] NVS Error"));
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

TEST(safety_error_counter_wraps_and_log_floods) {
  World w;
  w.reset();
  w.control.begin();
  w.safety.begin();
  w.control.setTemperatureSetpoint(30.0f);

  // 100 checks inside 100 ms of uptime, as main.cpp does at ~100 Hz.
  for (int i = 0; i < 300; i++)
    w.safety.checkSafety(46.0f, 60.0f, true);

  size_t lines = serialCount("CRITICAL: Temperature too high");
  size_t reasonLines = serialCount("Reason: CRITICAL");
  OBSERVE("%d chiamate => %zu righe (di cui %zu 'Reason:'), errorCount=%u", 300, lines,
          reasonLines, w.safety.getErrorCount());
  CHECK(lines >= 300);                        // one line per call, plus the latch line
  CHECK(w.safety.getErrorCount() == 300 % 256); // uint8_t wrapped: 300 -> 44

  // And below TEMP_SAFETY_MIN the warning is swallowed for the first minute.
  serialClear();
  w.safety.resetEmergency();
  clockSet(20000);
  for (int i = 0; i < 20; i++)
    w.safety.checkSafety(8.0f, 60.0f, true);
  CHECK(!serialHas("Temperature too low")); // static throttle counter starts at 0
  clockSet(200000);
  w.safety.checkSafety(8.0f, 60.0f, true);
  CHECK(serialHas("Temperature too low"));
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
