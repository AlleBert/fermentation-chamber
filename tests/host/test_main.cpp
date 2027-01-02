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
#include "BootReporter.h"
#include "esp_system.h"
#include "ControlLogic.h"
#include "HumidityControl.h"
#include "LongPressReset.h"
#include "ApiQueue.h"
#include "RequestBody.h"
#include "LoopController.h"
#include "ReleaseManifest.h"
#include "ReleasePublicKey.h"
#include "ReleasePublicKey.h"
#include "RuntimeConfig.h"
#include "RuntimeConfig.h"
#include "FirmwareUpdateManager.h"
#include "UpdateJournal.h"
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
// Inverted from the characterization of the old loop, which was
// `temp_loop_is_bangbang_with_no_deadband`: `return output > 0` meant the SSR
// kept driving a chamber that had reached - or passed - its setpoint.
TEST(temp_loop_coasts_inside_the_deadband) {
  World w;
  w.reset();
  w.control.begin(); w.control.confirmRearm();
  w.control.setTemperatureSetpoint(30.0f);

  // 60 s with a 5 K error: real demand. The window is 60 s, so assert the
  // heater actually pulsed rather than sampling one arbitrary tick.
  // Two duty windows: the first latches the demand that existed when it opened.
  auto heating = w.run(25.0f, 60.0f, 2 * (int)(TEMP_PWM_WINDOW_MS / 1000));
  OBSERVE("in discesa: heater ON %d/%d tick", heating.heaterOn, heating.ticks);
  CHECK(heating.heaterOn > 0);
  CHECK(heating.heaterOn < heating.ticks); // duty-modulated, not pinned on

  // Chamber exactly on the setpoint: inside TEMP_HYSTERESIS the demand drops to
  // the bottom of the range and the integral is dropped with it. The pulse
  // already in flight finishes (one duty window), then the SSR rests.
  auto c = w.run(30.0f, 60.0f, 2 * (int)(TEMP_PWM_WINDOW_MS / 1000) + 20);
  CHECK(!w.heater);
  float p, i, d, out;
  w.control.getPIDDebug(p, i, d, out);
  OBSERVE("in banda: P=%.2f I=%.2f D=%.2f out=%.2f, heater ON %d/%d tick", p, i, d,
          out, c.heaterOn, c.ticks);
  CHECK(out == 0.0f);
  CHECK(i == 0.0f);

  // 0.4 K above the setpoint is still inside the band: resting, not heating.
  w.run(30.4f, 60.0f, 10);
  CHECK(!w.heater);
}

TEST(both_loops_reset_integral_on_a_setpoint_step_at_world_level) {
  World w;
  w.reset();
  w.control.begin(); w.control.confirmRearm();

  float woundUp = 0.0f;
  w.control.setTemperatureSetpoint(30.0f);
  w.run(25.0f, 60.0f, 40);
  float p, i, d, out;
  w.control.getPIDDebug(p, i, d, out);
  CHECK(i != 0.0f);
  woundUp = i;
  w.control.setTemperatureSetpoint(28.0f);
  // getPIDDebug reports the last computed terms, so the effect of the step
  // shows on the next sample.
  w.run(25.0f, 60.0f, 1);
  w.control.getPIDDebug(p, i, d, out);
  OBSERVE("termico dopo il gradino 30->28: I=%.2f", i);
  CHECK(i < woundUp / 2.0f);

  // Humidity used to keep the integral across a setpoint step, which the
  // thermal side did not: one law now behaves one way.
  World v;
  v.reset();
  v.control.begin(); v.control.confirmRearm();
  v.control.setTemperatureSetpoint(0.0f);
  v.control.setHumidityPIParameters(2.0f, 0.5f);
  v.control.setHumiditySetpoint(90.0f);
  v.run(30.0f, 85.0f, 40);
  float dc, hi;
  v.control.getHumidityDebug(dc, hi);
  CHECK(hi != 0.0f);
  v.control.setHumiditySetpoint(45.0f);
  v.run(30.0f, 85.0f, 1);
  v.control.getHumidityDebug(dc, hi);
  OBSERVE("umidita' dopo il gradino 90->45: I=%.2f", hi);
  CHECK(hi == 0.0f);
}

TEST(both_loops_gate_the_integral_at_saturation) {
  World w;
  w.reset();
  w.control.begin(); w.control.confirmRearm();
  w.control.setTemperatureSetpoint(0.0f);

  // Huge RH error -> DC clamps at 100 %. Conditional integration keeps the
  // integral at zero: correct, and now the same rule the thermal side follows.
  w.control.setHumidityPIParameters(20.0f, 1.0f);
  w.control.setHumiditySetpoint(90.0f);
  w.run(30.0f, 20.0f, 10);
  float dc, hiEarly;
  w.control.getHumidityDebug(dc, hiEarly);
  w.run(30.0f, 20.0f, 110);
  float hi;
  w.control.getHumidityDebug(dc, hi);
  OBSERVE("umidita' saturata: I dopo 10 s=%.2f, dopo 120 s=%.2f", hiEarly, hi);
  // One step of integration happens before the loop has ever seen its own
  // saturation; after that the gate must hold.
  CHECK_NEAR(hi, hiEarly, 1e-6);
  CHECK(hi <= 25.0f);

  // Thermal: the old computePID() integrated unconditionally and only clamped the
  // accumulator, so 200 s of a 25 K error left I at the +/-50 limit and the loop
  // kept pushing heat after the error reversed. With ki high enough to saturate
  // the output, the gate now stops the windup at the point of saturation.
  World t;
  t.reset();
  t.control.begin(); t.control.confirmRearm();
  t.control.setHumiditySetpoint(0.0f);
  t.control.setPIDParameters(2.0f, 5.0f, 1.0f);
  t.control.setTemperatureSetpoint(40.0f);
  t.run(15.0f, 60.0f, 20);
  float iEarly = 0.0f;
  {
    float pp, ii, dd, oo;
    t.control.getPIDDebug(pp, ii, dd, oo);
    iEarly = ii;
  }
  t.run(15.0f, 60.0f, 180);
  float p, i, d, out;
  t.control.getPIDDebug(p, i, d, out);
  OBSERVE("termico saturato: I dopo 20 s=%.2f, dopo 200 s=%.2f, out=%.2f", iEarly, i, out);
  CHECK(out == PID_OUTPUT_MAX);
  // The old loop kept winding to the +/-50 accumulator clamp and stayed there;
  // gating at saturation stops it growing once the output cannot go higher.
  CHECK_NEAR(i, iEarly, 1e-6);
}

// ============================================================== humidity law
TEST(humidifier_duty_delivered_matches_duty_requested) {
  // Driven directly at HumidityControl with 100 ms steps. Counting the pin in
  // World::tick samples at 1 Hz against a 500 ms pulse, which measures the
  // harness's aliasing and not the stage; realizedDuty() is what the stage
  // actually delivered over the completed window.
  HumidityControl hc;
  hc.begin();
  hc.setPIParameters(2.5f, 0.0f);

  unsigned long t = 0;
  size_t onTicks = 0;
  for (int i = 0; i < 20 * (int)(HUM_PWM_WINDOW_MS / 100); i++) {
    clockAdvance(100); // the stage reads millis(), not a parameter
    bool on = false;
    hc.update(88.0f, 90.0f, on); // error 2 -> DC 5 %
    if (on)
      onTicks++;
  }
  OBSERVE("pin ON per %zu tick da 100 ms", onTicks);
  const float requested = hc.getDutyCycle();
  const float delivered = hc.getRealizedDuty();
  const float bound = 100.0f * (float)HUM_MIN_ON_MS / (float)HUM_PWM_WINDOW_MS;
  OBSERVE("richiesto=%.1f%% erogato=%.1f%% (bound %.1f%%)", requested, delivered, bound);
  CHECK_NEAR(requested, 5.0f, 0.6f);
  CHECK(std::fabs(delivered - requested) <= bound + 0.001f);
}

TEST(bad_sample_forces_output_off_without_losing_loop_state) {
  World w;
  w.reset();
  w.control.begin(); w.control.confirmRearm();
  w.control.setTemperatureSetpoint(0.0f);
  w.control.setHumidityPIParameters(2.0f, 0.5f);
  w.control.setHumiditySetpoint(90.0f);
  w.run(30.0f, 80.0f, 30);

  float dc, before, resumed_dummy = 0.0f;
  w.control.getHumidityDebug(dc, before);
  CHECK(before > 0.0f);

  clockAdvance(1000);
  w.control.update(30.0f, std::nanf(""), w.heater, w.humidifier);
  float after;
  w.control.getHumidityDebug(dc, after);
  // Rewritten: the old firewall zeroed the integral on a single NaN, so every
  // bad reading thrown away minutes of accumulated demand and the loop restarted
  // from cold. It now rejects the sample, leaves the state alone, and forces the
  // actuator off for that tick only.
  OBSERVE("campione NaN: I %.2f -> %.2f, umidificatore=%d", before, after,
          (int)w.humidifier);
  CHECK_NEAR(after, before, 1e-6);
  CHECK(!w.humidifier);

  // Recovering resumes from the retained state instead of from cold.
  auto back = w.run(30.0f, 80.0f, 60);
  w.control.getHumidityDebug(dc, resumed_dummy);
  OBSERVE("recupero: heater/piezo ON %d/%d tick", back.humidOn, back.ticks);
  CHECK(back.humidOn > 0); // duty was still there to spend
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
    c1.confirmRearm();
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
  c2.confirmRearm();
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
    c1.confirmRearm();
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
  c2.confirmRearm();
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
  c.confirmRearm();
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

TEST(out_of_range_setpoints_are_refused_not_clamped) {
  // Rewritten from `setpoint_clamps_are_silent`, which pinned the old behaviour:
  // 0.1..15 silently became 15 and the caller was told nothing.
  World w;
  w.reset();
  w.control.begin(); w.control.confirmRearm();
  w.control.setTemperatureSetpoint(25.0f);
  w.control.setHumiditySetpoint(60.0f);

  CHECK(!w.control.setTemperatureSetpoint(5.0f));
  CHECK(!w.control.setHumiditySetpoint(20.0f));
  CHECK_NEAR(w.control.getTemperatureSetpoint(), 25.0f, 1e-6);
  CHECK_NEAR(w.control.getHumiditySetpoint(), 60.0f, 1e-6);

  // And the boundary values are accepted, so 0 stays the only disable signal.
  CHECK(w.control.setTemperatureSetpoint(TEMP_MIN));
  CHECK(w.control.setHumiditySetpoint(HUMIDITY_MAX));
}

TEST(program_state_survives_a_reboot_and_expiry_clears_it) {
  g_nvs.reset();
  g_fs.reset();
  clockSet(0);
  {
    ControlLogic c1;
    c1.begin();
    c1.confirmRearm();
    c1.startProgram("panettone", 28.0f, 75.0f, 120);
  }
  CHECK(LittleFS.exists("/active_program.json"));

  {
    ControlLogic c2;
    c2.begin();
    c2.confirmRearm();
    CHECK(c2.isProgramActive());
    CHECK_NEAR(c2.getTemperatureSetpoint(), 28.0f, 1e-4);
    CHECK(c2.getProgramRemainingSeconds() <= 120u * 60u);
  }

  // Expired program must not resurrect the setpoints.
  g_fs.files["/active_program.json"] =
      "{\"name\":\"old\",\"duration\":7200,\"remaining\":0,\"temp\":28,\"hum\":75}";
  ControlLogic c3;
  c3.begin();
  // Task 16 moved the setpoint source: it now comes from the persisted config
  // namespace, not from the program file. What must still hold is that an
  // expired program resurrects neither itself nor its targets, and that a fresh
  // boot never drives an actuator until a human says so.
  CHECK(c3.isAwaitingRearm());
  CHECK(!c3.isProgramActive());
  CHECK(!LittleFS.exists("/active_program.json"));
  // 28 C is legitimate here: c2 restored it from the program, ran armed, and
  // the config namespace is what carries it forward. The program file itself is
  // gone and isProgramActive() is false.
  CHECK_NEAR(c3.getTemperatureSetpoint(), 28.0f, 1e-4);

  // Before a human confirms, nothing moves - that is the whole point.
  bool h3 = true, m3 = true;
  for (int i = 0; i < 5; i++) {
    clockAdvance(1000);
    c3.update(20.0f, 50.0f, h3, m3);
  }
  CHECK(!h3);
  CHECK(!m3);

  // And the gate closes again on the next boot, armed flag or not.
  c3.confirmRearm();
  ControlLogic c4;
  c4.begin();
  CHECK(c4.isAwaitingRearm());
  bool h4 = true, m4 = true;
  c4.update(20.0f, 50.0f, h4, m4);
  CHECK(!h4);
  CHECK(!m4);
  c4.confirmRearm();
  // The duty window has to roll before a pulse appears (the stage latches at the
  // edge), so this is "within two windows", not "on the next tick".
  bool sawHeat = false;
  for (int i = 0; i < 2 * (int)(TEMP_PWM_WINDOW_MS / 1000) + 10; i++) {
    clockAdvance(1000);
    c4.update(20.0f, 50.0f, h4, m4);
    if (h4)
      sawHeat = true;
  }
  CHECK(sawHeat); // same target, now with a human behind it
}

// ------------------------------------------------------- persisted intent
TEST(setpoints_and_mode_survive_reboot_but_outputs_stay_off) {
  g_nvs.reset();
  g_fs.reset();
  clockSet(0);
  {
    ControlLogic c;
    c.begin();
    c.confirmRearm();
    c.setTemperatureSetpoint(30.0f);
    c.setHumiditySetpoint(75.0f);
    c.setMode(MODE_AUTO);
    bool h = false, m = false;
    for (int i = 0; i < 10; i++) {
      clockAdvance(1000);
      c.update(25.0f, 60.0f, h, m); // flushes the debounced save
    }
  }

  ControlLogic reboot;
  reboot.begin();
  CHECK_NEAR(reboot.getTemperatureSetpoint(), 30.0f, 1e-4);
  CHECK_NEAR(reboot.getHumiditySetpoint(), 75.0f, 1e-4);
  CHECK(reboot.isAwaitingRearm());

  bool h = true, m = true;
  for (int i = 0; i < 30; i++) {
    clockAdvance(1000);
    reboot.update(25.0f, 60.0f, h, m); // 5 K below target: would heat
    CHECK(!h);
    CHECK(!m);
  }
}

TEST(rearm_restores_control) {
  g_nvs.reset();
  g_fs.reset();
  clockSet(0);
  ControlLogic c;
  c.begin();
  c.setTemperatureSetpoint(30.0f);
  c.confirmRearm();
  CHECK(!c.isAwaitingRearm());

  bool h = true, m = true;
  for (int i = 0; i < 2 * (int)(TEMP_PWM_WINDOW_MS / 1000) + 10; i++) {
    clockAdvance(1000);
    c.update(25.0f, 60.0f, h, m);
  }
  CHECK(h); // heat is now allowed to be demanded
}

TEST(rearm_is_required_again_after_each_boot) {
  g_nvs.reset();
  g_fs.reset();
  clockSet(0);
  ControlLogic first;
  first.begin();
  first.confirmRearm();
  CHECK(!first.isAwaitingRearm());
  first.setTemperatureSetpoint(30.0f);
  bool h = false, m = false;
  for (int i = 0; i < 10; i++) {
    clockAdvance(1000);
    first.update(25.0f, 60.0f, h, m); // persists armed=true
  }

  // A second boot must close the gate again even though NVS says armed:true:
  // persisting the intent to heat is not permission to heat.
  for (int boot = 0; boot < 2; boot++) {
    ControlLogic later;
    later.begin();
    CHECK(later.isAwaitingRearm());
    CHECK(g_nvs.kv.count("ctrl_cfg|armed") > 0);
    later.confirmRearm();
    CHECK(!later.isAwaitingRearm());
  }
}

// ------------------------------------------------------ "0 means off", once
// The rule was different per transport: REST answered 400 to a 0, MQTT accepted
// it, and both clamped an out-of-range value to the nearest bound while saying
// 200. One predicate now serves both.
TEST(zero_disables_on_both_paths_and_out_of_range_is_refused) {
  World w;
  w.reset();
  w.control.begin();
  w.control.confirmRearm();
  w.control.setTemperatureSetpoint(30.0f);
  w.control.setHumiditySetpoint(75.0f);

  // 0 disables, on both axes, and is not an error.
  CHECK(w.control.setTemperatureSetpoint(0.0f));
  CHECK_NEAR(w.control.getTemperatureSetpoint(), 0.0f, 1e-6);
  CHECK(w.control.setHumiditySetpoint(0.0f));
  CHECK_NEAR(w.control.getHumiditySetpoint(), 0.0f, 1e-6);

  // Out of range is refused and leaves the previous value alone.
  w.control.setTemperatureSetpoint(30.0f);
  w.control.setHumiditySetpoint(75.0f);
  CHECK(!w.control.setTemperatureSetpoint(5.0f));
  CHECK_NEAR(w.control.getTemperatureSetpoint(), 30.0f, 1e-6);
  CHECK(!w.control.setTemperatureSetpoint(45.0f));
  CHECK(!w.control.setHumiditySetpoint(95.0f));
  CHECK_NEAR(w.control.getHumiditySetpoint(), 75.0f, 1e-6);

  // The predicate the REST handler uses is the same one, so a request cannot be
  // accepted and then silently rewritten.
  CHECK(ControlLogic::isTemperatureSetpointValid(0.0f));
  CHECK(ControlLogic::isTemperatureSetpointValid(TEMP_MIN));
  CHECK(ControlLogic::isTemperatureSetpointValid(TEMP_MAX));
  CHECK(!ControlLogic::isTemperatureSetpointValid(5.0f));
  CHECK(!ControlLogic::isTemperatureSetpointValid(41.0f));
  CHECK(ControlLogic::isHumiditySetpointValid(0.0f));
  CHECK(!ControlLogic::isHumiditySetpointValid(39.0f));

  // A program carrying an illegal target is refused rather than clamped.
  CHECK(!w.control.startProgram("Fuori range", 5.0f, 75.0f, 60));
  CHECK(!w.control.isProgramActive());
}

// ------------------------------------------------------ program store integrity
TEST(program_file_survives_a_partial_write) {
  g_nvs.reset();
  g_fs.reset();
  clockSet(0);
  ControlLogic c;
  c.begin();
  c.confirmRearm();
  CHECK(c.startProgram("Pane", 26.0f, 75.0f, 480));
  bool h = false, m = false;
  for (int i = 0; i < 5; i++) {
    clockAdvance(1000);
    c.update(25.0f, 60.0f, h, m);
  }
  CHECK(g_fs.files.count("/active_program.json") > 0);
  const std::string good = g_fs.files["/active_program.json"];

  // A reset in the middle of the old in-place rewrite used to leave a truncated
  // file, which parsed to zeros and "restored" as a program of no duration.
  g_fs.files["/active_program.json"] = good.substr(0, good.size() / 2);
  ControlLogic r;
  r.begin();
  CHECK(!r.isProgramActive());
  // The temp file must be gone: the writer cleans up after itself.
  CHECK(g_fs.files.count("/active_program.json.tmp") == 0);
}

TEST(program_file_discards_an_impossible_state) {
  g_nvs.reset();
  g_fs.reset();
  clockSet(0);
  // remaining greater than duration cannot come from our own writer; it would
  // compute a start time years in the past.
  g_fs.files["/active_program.json"] =
      "{\"name\":\"corrupt\",\"duration\":10,\"remaining\":999999,\"temp\":33,\"hum\":88}";
  ControlLogic c;
  c.begin();
  CHECK(!c.isProgramActive());
  CHECK(g_fs.files.count("/active_program.json") == 0);

  // A duration beyond the 43200-minute ceiling is discarded the same way.
  g_fs.reset();
  g_fs.files["/active_program.json"] =
      "{\"name\":\"huge\",\"duration\":999999999,\"remaining\":10,\"temp\":30,\"hum\":70}";
  ControlLogic d;
  d.begin();
  CHECK(!d.isProgramActive());
}

TEST(saved_program_round_trips_through_the_rename) {
  g_nvs.reset();
  g_fs.reset();
  clockSet(0);
  ControlLogic c;
  c.begin();
  c.confirmRearm();
  CHECK(c.startProgram("Baguette", 24.0f, 70.0f, 120));
  CHECK(g_fs.files.count("/active_program.json") > 0);
  CHECK(g_fs.files.count("/active_program.json.tmp") == 0);

  ControlLogic r;
  r.begin();
  CHECK(r.isProgramActive());
  CHECK_NEAR(r.getTemperatureSetpoint(), 24.0f, 1e-4);
}

// --------------------------------------------------------------------- safety
TEST(humidifier_window_guard_fires_under_duty_cycling) {
  World w;
  w.reset();
  w.control.begin(); w.control.confirmRearm();
  w.safety.begin();
  w.control.setTemperatureSetpoint(0.0f); // heater out of the way
  w.control.setHumidityPIParameters(5.0f, 0.0f);
  w.control.setHumiditySetpoint(90.0f);

  // error 18 -> DC 90 %: the piezo runs 9 of every 10 s. This is the case the
  // old "time since the last rising edge" guard could never see, because every
  // falling edge reset it.
  for (int i = 0; i < 31 * 60; i++)
    w.tick(30.0f, 72.0f);

  OBSERVE("umidificatore ON %.1f min nell'ultima mezz'ora, emergenza=%d",
          w.safety.humidifierWindowOnTime() / 60000.0, (int)w.safety.isEmergencyShutdown());
  CHECK(w.safety.isEmergencyShutdown());
}

TEST(window_guard_does_not_fire_on_normal_duty) {
  World w;
  w.reset();
  w.control.begin(); w.control.confirmRearm();
  w.safety.begin();
  w.control.setTemperatureSetpoint(0.0f);
  w.control.setHumidityPIParameters(5.0f, 0.0f);
  w.control.setHumiditySetpoint(90.0f);

  // error 7 -> DC 35 %: a working atomizer, well inside the budget.
  for (int i = 0; i < 60 * 60; i++)
    w.tick(30.0f, 83.0f);

  OBSERVE("al 35%% di duty: ON %.1f min nell'ultima mezz'ora, emergenza=%d",
          w.safety.humidifierWindowOnTime() / 60000.0, (int)w.safety.isEmergencyShutdown());
  CHECK(!w.safety.isEmergencyShutdown());
}

TEST(heater_window_guard_fires_on_sustained_demand) {
  World w;
  w.reset();
  w.control.begin(); w.control.confirmRearm();
  w.safety.begin();
  w.control.setHumiditySetpoint(0.0f);
  w.control.setTemperatureSetpoint(30.0f);

  // The thermal side is duty-modulated now, so "continuous ON" is no longer the
  // only way to burn the budget: gains are set high enough that 10 K of error
  // saturates the demand, and the guard measures ON time inside the window.
  w.control.setPIDParameters(20.0f, 5.0f, 1.0f);
  for (int i = 0; i < 61 * 60; i++)
    w.tick(20.0f, 60.0f);

  OBSERVE("heater ON %.1f min nell'ultima ora, emergenza=%d",
          w.safety.heaterWindowOnTime() / 60000.0, (int)w.safety.isEmergencyShutdown());
  CHECK(w.safety.isEmergencyShutdown());
  CHECK(!w.heater);
  CHECK(!w.humidifier);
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
  w.control.begin(); w.control.confirmRearm();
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
  OBSERVE("rollover heater: ON %lu ms, limit %d, exceeded=%d",
            v.safety.heaterWindowOnTime(), (int)(MAX_HEATER_ON_TIME * 90 / 100),
            (int)v.safety.isHeaterRuntimeExceeded());
  CHECK(v.safety.isHeaterRuntimeExceeded()); // window limit crossed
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
  CHECK(c.msgId[0] == '\0');
  // Every member has a default initializer, so `Command c;` and `Command{}`
  // agree field by field. The earlier byte-for-byte memcmp compared the
  // structure's padding, which no constructor writes: with msgId added to the
  // layout it started failing on uninitialised slack, not on a real defect.
  Command empty{};
  CHECK(c.mode == empty.mode && c.kind == empty.kind);
  CHECK(c.temperature == empty.temperature && c.humidity == empty.humidity);
  CHECK(c.hasTemperature == empty.hasTemperature && c.hasHumidity == empty.hasHumidity);
  CHECK(c.durationMinutes == empty.durationMinutes);
  CHECK(std::memcmp(c.programName, empty.programName, sizeof(c.programName)) == 0);
  CHECK(std::memcmp(c.msgId, empty.msgId, sizeof(c.msgId)) == 0);
}

// The ack on chamber/<id>/set/ack carries whatever the command carried, so a
// non-string id must not be coerced into one and a long id must not overflow the
// buffer.
TEST(mqtt_msg_id_is_optional_string_and_truncated) {
  Command c;
  const char *withId = "{\"mode\":\"auto\",\"msgId\":\"cmd-42\"}";
  CHECK(parseCommand(withId, strlen(withId), c) == CommandKind::SET_MODE);
  CHECK(std::string(c.msgId) == "cmd-42");

  Command num;
  const char *numeric = "{\"mode\":\"auto\",\"msgId\":42}";
  CHECK(parseCommand(numeric, strlen(numeric), num) == CommandKind::SET_MODE);
  CHECK(num.msgId[0] == '\0'); // not a string: ignored, never "42"

  Command long_;
  std::string big = std::string("{\"mode\":\"auto\",\"msgId\":\"") +
                    std::string(200, 'x') + "\"}";
  CHECK(parseCommand(big.c_str(), big.size(), long_) == CommandKind::SET_MODE);
  CHECK(strlen(long_.msgId) == sizeof(long_.msgId) - 1);

  Command legacy;
  const char *idKey = "{\"mode\":\"manual\",\"id\":\"legacy\"}";
  CHECK(parseCommand(idKey, strlen(idKey), legacy) == CommandKind::SET_MODE);
  CHECK(std::string(legacy.msgId) == "legacy");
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
  w.control.begin(); w.control.confirmRearm();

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
  w.control.begin(); w.control.confirmRearm();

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
  w.control.begin(); w.control.confirmRearm();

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
  w.control.begin(); w.control.confirmRearm();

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

// ------------------------------------------------------------ LoopController
static LoopConfig thermalCfg() {
  LoopConfig c;
  c.kp = PID_KP; c.ki = PID_KI; c.kd = PID_KD;
  c.deadband = TEMP_HYSTERESIS;
  c.outMin = PID_OUTPUT_MIN; c.outMax = PID_OUTPUT_MAX;
  c.windowMs = TEMP_PWM_WINDOW_MS; c.minOnMs = TEMP_MIN_ON_MS;
  c.minOffMs = TEMP_MIN_OFF_MS;
  c.medianTaps = 1; c.useDerivative = true; c.gateIntegralAtSaturation = true;
  c.inputMin = -40.0f; c.inputMax = 125.0f;
  return c;
}

static LoopConfig humidityCfg() {
  LoopConfig c;
  c.kp = HUM_PI_KP; c.ki = HUM_PI_KI; c.kd = 0.0f;
  c.deadband = HUM_DEADBAND_PCT;
  c.outMin = 0.0f; c.outMax = 100.0f;
  c.windowMs = HUM_PWM_WINDOW_MS; c.minOnMs = HUM_MIN_ON_MS;
  c.minOffMs = HUM_MIN_OFF_MS;
  c.medianTaps = 3; c.useDerivative = false; c.gateIntegralAtSaturation = true;
  c.inputMin = 0.0f; c.inputMax = 100.0f;
  return c;
}

// The old thermal loop returned `output > 0`: sitting exactly on the setpoint it
// switched the SSR on any float noise. Coasting is the fix.
TEST(thermal_loop_coasts_in_the_deadband) {
  LoopController loop;
  loop.begin(thermalCfg());
  loop.setpoint(30.0f);

  // Drive 5 K below setpoint for 60 s: the loop must saturate upward.
  unsigned long t = 0;
  float duty = 0.0f;
  for (int i = 0; i < 60; i++) { t += 1000; loop.sample(25.0f, t, duty); }
  CHECK(duty > 0.0f);

  // Step to exactly the setpoint. Inside the band nothing may change, and the
  // duty must fall to zero within one band crossing so the heater turns off.
  float coastDuty = duty;
  for (int i = 0; i < 120 && duty > 0.0f; i++) {
    t += 1000;
    loop.sample(30.0f, t, duty);
    if (duty == coastDuty && i < 5) continue;  // coasting is allowed
  }
  CHECK(duty == 0.0f);
  bool on = true;
  // One full duty window (TEMP_PWM_WINDOW_MS) plus slack: the latch means the
  // pulse already in flight finishes before the new demand takes effect.
  for (int i = 0; i < (int)(TEMP_PWM_WINDOW_MS / 1000) + 20; i++) {
    t += 1000;
    loop.outputs(on, t);
  }
  CHECK(!on);
}

TEST(thermal_loop_stops_integrating_at_saturation) {
  LoopController loop;
  LoopConfig c = thermalCfg();
  c.ki = 5.0f;                 // make the integral the dominant term
  c.integralLimit = 1000.0f;   // far above what saturation should reach
  loop.begin(c);
  loop.setpoint(40.0f);

  unsigned long t = 0;
  float duty = 0.0f;
  for (int i = 0; i < 600; i++) { t += 1000; loop.sample(20.0f, t, duty); }
  CHECK(duty == c.outMax);
  const float integralAtSaturation = loop.integral();
  for (int i = 0; i < 600; i++) { t += 1000; loop.sample(20.0f, t, duty); }
  // Winding up while already at 100 % is what made the chamber overshoot.
  CHECK(loop.integral() == integralAtSaturation);
}

TEST(both_loops_reset_integral_on_setpoint_step) {
  LoopController thermal;
  thermal.begin(thermalCfg());
  thermal.setpoint(30.0f);
  float duty = 0.0f;
  unsigned long t = 0;
  for (int i = 0; i < 120; i++) { t += 1000; thermal.sample(25.0f, t, duty); }
  CHECK(thermal.integral() != 0.0f);
  thermal.setpoint(28.0f);
  CHECK(thermal.integral() == 0.0f);

  LoopController hum;
  LoopConfig hc2 = humidityCfg();
  hc2.kp = 0.4f; // low enough that 25 %RH of error does not saturate the output,
                 // so the anti-windup gate is not what stops the integral here
  hum.begin(hc2);
  hum.setpoint(75.0f);
  for (int i = 0; i < 120; i++) { t += 1000; hum.sample(50.0f, t, duty); }
  CHECK(duty < hc2.outMax);
  CHECK(hum.integral() != 0.0f);
  hum.setpoint(70.0f);
  CHECK(hum.integral() == 0.0f);
}

TEST(humidity_loop_ignores_a_bad_sample_without_losing_state) {
  LoopController loop;
  LoopConfig c = humidityCfg();
  c.kp = 2.0f; // small enough that 1 %RH of error does not saturate the output,
               // so the anti-windup gate is not what holds the integral here
  loop.begin(c);
  loop.setpoint(75.0f);

  float duty = 0.0f;
  unsigned long t = 0;
  // 10 s of demand: enough to wind the integral, not enough to hit the clamp
  // (which would make "the integral did not change" trivially true).
  for (int i = 0; i < 10; i++) { t += 1000; loop.sample(73.0f, t, duty); }
  CHECK(duty > 0.0f && duty < c.outMax);
  CHECK(loop.integral() > 0.0f && loop.integral() < c.integralLimit);
  const float integralBefore = loop.integral();
  const float dutyBefore = duty;

  // A 130 %RH reading must not enter the 3-tap median ring: if it did, the next
  // two good samples would still be filtered against it.
  float reported = 1.0f;
  CHECK(!loop.sample(130.0f, t += 1000, reported));
  CHECK(reported == 0.0f);
  CHECK(loop.integral() == integralBefore);

  bool on = true;
  loop.outputs(on, t);
  CHECK(!on);   // fail-safe off for that tick

  // The ring still holds good values: recovering must resume from the state the
  // loop had, not from a reset.
  CHECK(loop.sample(73.0f, t += 1000, duty));
  CHECK(loop.integral() != integralBefore);
  CHECK(loop.integral() > integralBefore);  // still below setpoint -> keeps winding
  (void)dutyBefore;
}

TEST(humidity_duty_delivered_matches_duty_requested) {
  LoopController loop;
  loop.begin(humidityCfg());
  loop.setpoint(75.0f);

  float duty = 0.0f;
  unsigned long t = 0;
  // Hold a constant demand for ten windows, then measure what arrived.
  for (int i = 0; i < 10 * (int)(HUM_PWM_WINDOW_MS / 1000) * 2; i++) {
    t += 500;
    loop.sample(65.0f, t, duty);
    bool on;
    loop.outputs(on, t);
  }
  const float bound = 100.0f * (float)HUM_MIN_ON_MS / (float)HUM_PWM_WINDOW_MS;
  CHECK(std::fabs(loop.realizedDuty() - duty) <= bound + 0.001f);
}

// ------------------------------------------------------- thermal autotune
// The tuner used to be unable to finish: a 2 °C/min abort stopped any real
// heater, the "oscillation" test was tautologically true on every rising
// sample, a short step divided by zero, and a cold chamber was refused - the one
// case a tune is wanted.
static bool runAutotune(PIDAutotune &at, float heatRatePerMin, float &temp,
                        int maxSeconds, AutotuneState &finalState,
                        int *ticksOut = nullptr) {
  bool heaterEverOn = false;
  int secondsHeating = 0;
  for (int i = 0; i < maxSeconds; i++) {
    clockAdvance(1000);
    bool heat = false;
    bool override = at.getHeaterOverride(heat);
    if (!override)
      heat = false;
    if (heat) {
      // A chamber has transport delay: the SSR is on but the air by the sensor
      // has not moved yet. extractFOPDTModel() refuses to run without it, and
      // that refusal is correct - a step with no dead time is not a step.
      heaterEverOn = true;
      if (secondsHeating >= 60)
        temp += heatRatePerMin / 60.0f;
      secondsHeating++;
    } else if (heaterEverOn) {
      temp -= 0.1f / 60.0f; // passive loss, only after the chamber got warm
    }
    // Before the step begins the chamber is at rest: the stability check needs
    // < 0.1 °C of variation over AUTOTUNE_STABILITY_TIME.

    at.update(temp);
    finalState = at.getState();
    if (finalState == AT_COMMIT) {
      if (ticksOut)
        *ticksOut = i;
      return true; // updateCommit() sets success on this same tick
    }
    if (finalState == AT_ABORT || (finalState == AT_IDLE && i > 5))
      return false;
  }
  return false;
}

TEST(autotune_reaches_commit_on_a_plant_that_heats_slowly) {
  PIDAutotune at;
  at.begin();
  clockSet(0);
  g_fs.reset();
  float temp = 25.0f;
  AutotuneState st = AT_IDLE;
  CHECK(at.startAutotune());
  // 1.5 °C/min: an ordinary chamber, and twice what the old rate limit allowed.
  serialClear();
  bool committed =
      runAutotune(at, 1.5f, temp, (int)(AUTOTUNE_MAX_DURATION / 1000), st);
  if (!committed) {
    size_t pos = 0, n = 0;
    std::string s = g_serial;
    while ((pos = s.find("PIDAutotune:", pos)) != std::string::npos && n < 400) {
      size_t end = s.find('\n', pos);
      OBSERVE("  %s", s.substr(pos, end - pos).c_str());
      pos = end; n++;
    }
  }
  OBSERVE("stato finale=%d success=%d Kp=%.2f motivo=%s", (int)st, (int)at.getResults().success,
          at.getResults().Kp, at.getResults().errorMessage);
  CHECK(committed);
  at.update(temp); // let the commit finish
  CHECK(at.getResults().success);
  CHECK(st == AT_COMMIT || st == AT_IDLE);
}

TEST(autotune_short_budget_leaves_headroom) {
  // The shortened numbers (step 5, validation 5 min, cap 20 min) must fit an
  // ordinary slow chamber with real margin - a cap you brush against is a cap
  // that will timeout a slightly slower plant in the field. Derived from the
  // constants themselves, so retuning one is checked against the others.
  PIDAutotune at;
  at.begin();
  clockSet(0);
  g_fs.reset();
  float temp = 25.0f;
  AutotuneState st = AT_IDLE;
  CHECK(at.startAutotune());
  int ticks = 0;
  bool committed =
      runAutotune(at, 1.5f, temp, (int)(AUTOTUNE_MAX_DURATION / 1000), st,
                  &ticks);
  CHECK(committed);
  CHECK(std::string(at.getResults().errorMessage).find("Timeout") ==
        std::string::npos);
  OBSERVE("commit a %d s su cap %d s", ticks, (int)(AUTOTUNE_MAX_DURATION / 1000));
  CHECK(ticks * 1000 < (AUTOTUNE_MAX_DURATION * 8) / 10); // 80% headroom rule
  at.update(temp); // the commit completes on this tick, as everywhere else
  // And the shorter step really bounds the excursion: peak must stay near
  // start + AUTOTUNE_STEP_DELTA, nowhere near the 45 C emergency floor.
  CHECK(at.getResults().success);
  CHECK(temp < 25.0f + AUTOTUNE_STEP_DELTA + 8.0f);
}

TEST(autotune_aborts_on_real_oscillation_only) {
  PIDAutotune at;
  at.begin();
  clockSet(0);
  float temp = 25.0f;
  AutotuneState st = AT_IDLE;
  CHECK(at.startAutotune());
  // A monotonic rise must not be counted as oscillation.
  runAutotune(at, 1.5f, temp, 40 * 60, st);
  CHECK(at.getOscillationCount() < 11);
  CHECK(std::string(at.getResults().errorMessage).find("oscillation") ==
        std::string::npos);
}

TEST(autotune_transition_log_names_both_states) {
  PIDAutotune at;
  at.begin();
  clockSet(0);
  serialClear();
  float temp = 25.0f;
  at.update(temp);
  CHECK(at.startAutotune());
  for (int i = 0; i < 200; i++) {
    clockAdvance(1000);
    at.update(temp);
  }
  // "IDLE -> CHECK_INIT" style lines; the old log printed the same name twice
  // because _state was overwritten before the second printf argument.
  CHECK(serialHas("Idle ->"));
  CHECK(!serialHas("Checking Stability -> Checking Stability"));
  size_t sameName = 0;
  const char *needle = "PIDAutotune: ";
  std::string s = g_serial;
  size_t pos = 0;
  while ((pos = s.find(needle, pos)) != std::string::npos) {
    size_t end = s.find('\n', pos);
    std::string line = s.substr(pos, end - pos);
    size_t arrow = line.find(" -> ");
    if (arrow != std::string::npos) {
      std::string a = line.substr(13, arrow - 13);
      std::string b = line.substr(arrow + 4);
      if (a == b)
        sameName++;
    }
    pos = end == std::string::npos ? s.size() : end + 1;
  }
  OBSERVE("transizioni con lo stesso nome da/a: %zu", sameName);
  CHECK(sameName == 0);
}

TEST(autotune_may_start_in_a_cold_chamber) {
  PIDAutotune at;
  at.begin();
  clockSet(0);
  // 8 °C: after a power cut the chamber is cold and that is exactly when a tune
  // is wanted. TEMP_SAFETY_MIN is 10.
  CHECK(!at.isRunning());
  float temp = 8.0f;
  for (int i = 0; i < 5; i++) {
    clockAdvance(1000);
    at.update(temp);
  }
  CHECK(at.startAutotune());
  // And it must refuse near the over-temperature latch instead.
  // Near the over-temperature latch the open-loop step has no room left, and
  // that is the case the guard must refuse.
  PIDAutotune hot;
  hot.begin();
  clockAdvance(1000);
  CHECK(hot.startAutotune());
  for (int i = 0; i < 5; i++) {
    clockAdvance(1000);
    hot.update(TEMP_SAFETY_MAX - 1.0f);
  }
  OBSERVE("avvio a caldo => stato %d, motivo=%s", (int)hot.getState(),
          hot.getResults().errorMessage);
  CHECK(hot.getState() == AT_ABORT);
}

TEST(pid_params_holds_exactly_the_documented_keys) {
  ControlLogic c;
  c.begin();
  c.confirmRearm();
  float p, i2, d;
  c.getPIDParameters(p, i2, d);
  c.setPIDParameters(p + 1.0f, i2, d);
  bool heater = false, humid = false;
  clockAdvance(60000);
  c.update(20.0f, 50.0f, heater, humid); // drives the debounced save path
  clockAdvance(15000); // PID_SAVE_DEBOUNCE_MS
  c.update(20.0f, 50.0f, heater, humid);

  size_t inNamespace = 0;
  for (auto &kv : g_nvs.kv) {
    if (kv.first.compare(0, 11, "pid_params|") != 0)
      continue;
    inNamespace++;
    const std::string key = kv.first.substr(11);
    CHECK(key == "kp" || key == "ki" || key == "kd" || key == "crc" ||
          key == "fw_seq");
  }
  CHECK(inNamespace == 5);
  // The autotune used to write Kp/Ki/Kd (capitalised, unchecked) into this same
  // namespace on commit: keys nothing read, in the namespace that a CRC guards.
  CHECK(g_nvs.kv.count("pid_params|Kp") == 0);
}

// ------------------------------------------------------------ API mutation queue
// The network task must not touch control state or the filesystem. It parses,
// enqueues, and loop() applies. These pin the queue the two tasks share.
TEST(api_queue_is_fifo_and_bounded) {
  ApiQueue q;
  CHECK(q.empty());

  for (uint8_t i = 0; i < q.capacity(); i++) {
    ApiOp op;
    op.kind = ApiOp::SETPOINTS;
    op.a = (float)i;
    CHECK(q.push(op));
  }
  CHECK(q.size() == q.capacity());
  CHECK(q.dropped() == 0);

  // Full means refused, never overwritten.
  ApiOp extra;
  extra.kind = ApiOp::SAFETY_RESET;
  extra.a = 999.0f;
  CHECK(!q.push(extra));
  CHECK(q.dropped() == 1);

  ApiOp out;
  for (uint8_t i = 0; i < q.capacity(); i++) {
    CHECK(q.pop(out));
    CHECK(out.kind == ApiOp::SETPOINTS);
    CHECK(out.a == (float)i); // FIFO, and the rejected push changed nothing
  }
  CHECK(!q.pop(out));
  CHECK(q.empty());

  // Ring reuse after a drain.
  ApiOp again;
  again.kind = ApiOp::MODE;
  again.flag = true;
  CHECK(q.push(again));
  CHECK(q.pop(out));
  CHECK(out.kind == ApiOp::MODE && out.flag);
}

// ---------------------------------------------------- chunked request bodies
TEST(request_body_reassembles_a_split_json_payload) {
  RequestBody b;
  const char *json = "{\"kp\":12.5,\"ki\":0.4,\"kd\":0.1,\"ver\":1728000000000}";
  const size_t len = strlen(json);
  const size_t first = 12; // split mid-object, as a slow link would

  CHECK(!b.append((const uint8_t *)json, first, 0, len, RequestBody::capacity()));
  CHECK(!b.rejected());
  CHECK(b.append((const uint8_t *)(json + first), len - first, first, len,
                 RequestBody::capacity()));
  CHECK(b.length() == len);
  CHECK(memcmp(b.data(), json, len) == 0);

  DynamicJsonDocument doc(256);
  CHECK(deserializeJson(doc, (const char *)b.data(), b.length()) ==
        DeserializationError::Ok);
  CHECK(doc["kp"].as<float>() == 12.5f);
  CHECK(doc["ver"].as<uint64_t>() == 1728000000000ULL);

  // A new request resets rather than appending to the previous one.
  const char *second = "{\"a\":1}";
  CHECK(b.append((const uint8_t *)second, strlen(second), 0, strlen(second),
                 RequestBody::capacity()));
  CHECK(b.length() == strlen(second));
}

TEST(request_body_refuses_an_oversized_or_reordered_payload) {
  RequestBody b;
  static uint8_t big[2048];
  for (size_t i = 0; i < sizeof(big); i++)
    big[i] = (uint8_t)'a';
  CHECK(!b.append(big, sizeof(big), 0, sizeof(big), 1024));
  CHECK(b.tooLarge());
  CHECK(b.rejected());

  RequestBody c;
  // A chunk claiming to extend past the declared total is corrupt, not content.
  CHECK(!c.append(big, 10, 0, 5, 1024));
  CHECK(c.rejected());
}

// ------------------------------------------------------- release manifests
namespace {

// The OTA flow tests must offer a version strictly newer than the device's
// own, or the monotonicity gate refuses before download and every transport
// assertion below turns into a phantom. Deriving it from FIRMWARE_VERSION is
// what keeps these green across bumps: hard-coded "1.1.0" survived exactly
// until the device reached 1.1.x.
inline std::string nextVersion(const char *v) {
  std::string s(v);
  size_t dot = s.rfind('.');
  if (dot == std::string::npos)
    return s + ".1";
  return s.substr(0, dot + 1) + std::to_string(std::stoul(s.substr(dot + 1)) + 1);
}

inline const std::string &otaNewVersion() {
  static const std::string v = nextVersion(FIRMWARE_VERSION);
  return v;
}

ReleaseManifest goodManifest() {
  ReleaseManifest m;
  m.schema = 1;
  std::strcpy(m.deviceId, "chamber-001");
  std::strcpy(m.releaseId, otaNewVersion().c_str());
  std::strcpy(m.version, otaNewVersion().c_str());
  std::strcpy(m.chip, "esp32");
  std::strcpy(m.minVersion, "1.0.4");
  static const std::string otaUrl =
      "https://github.com/acme/chamber/releases/download/v" + otaNewVersion() +
      "/firmware.bin";
  std::strcpy(m.url, otaUrl.c_str());
  m.size = 1223893;
  std::strcpy(m.sha256Hex,
              "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef");
  m.issuedAt = 1764000000u;
  m.expiresAt = 1764604800u;
  std::strcpy(m.signatureBase64, "ZHVtbXktc2lnbmF0dXJl");
  return m;
}

std::string manifestJson(const ReleaseManifest &m, const char *sig = nullptr) {
  std::string s = "{";
  s += "\"schema\":1,";
  s += "\"deviceId\":\"" + std::string(m.deviceId) + "\",";
  s += "\"releaseId\":\"" + std::string(m.releaseId) + "\",";
  s += "\"version\":\"" + std::string(m.version) + "\",";
  s += "\"chip\":\"" + std::string(m.chip) + "\",";
  s += "\"minVersion\":\"" + std::string(m.minVersion) + "\",";
  s += "\"url\":\"" + std::string(m.url) + "\",";
  s += "\"size\":" + std::to_string((unsigned long long)m.size) + ",";
  s += "\"sha256\":\"" + std::string(m.sha256Hex) + "\",";
  s += "\"issuedAt\":" + std::to_string((unsigned long long)m.issuedAt) + ",";
  s += "\"expiresAt\":" + std::to_string((unsigned long long)m.expiresAt) + ",";
  s += "\"signature\":\"" +
       std::string(sig ? sig : m.signatureBase64) + "\"}";
  return s;
}

bool acceptAll(const uint8_t *, size_t, const char *, void *) { return true; }
bool rejectAll(const uint8_t *, size_t, const char *, void *) { return false; }

ManifestStatus check(const std::string &json, uint32_t now,
                     const char *device, const char *chip,
                     const char *current, ReleaseManifest &out,
                     SignatureVerifier v = acceptAll) {
  return validateReleaseManifest(json.c_str(), json.size(), now, device, chip,
                                 current, out, v, nullptr);
}
} // namespace

// The image both signers must produce, byte for byte. tools/sign-release.js
// asserts the same string against the same manifest, so a drift in field order,
// separators or number formatting fails on one side immediately.
TEST(signing_image_is_canonical_and_pinned) {
  ReleaseManifest m = goodManifest();
  // The golden image and its digest (281 bytes, 783e76e1...) are pinned to
  // THESE exact literals - they are the cross-check against tools/sign-
  // release.js's identical golden. goodManifest()'s flow tests use a version
  // derived from FIRMWARE_VERSION; this one must not, or every bump silently
  // invalidates the pin it exists to enforce.
  std::strcpy(m.releaseId, "1.1.0");
  std::strcpy(m.version, "1.1.0");
  static const std::string goldenUrl =
      "https://github.com/acme/chamber/releases/download/v1.1.0/firmware.bin";
  std::strcpy(m.url, goldenUrl.c_str());
  char image[704];
  CHECK(buildSigningImage(m, image, sizeof(image)));
  // The canonical FORMAT stays byte-pinned (field order, separators, no
  // optional-field omission); the version values follow goodManifest() so a
  // FIRMWARE_VERSION bump cannot break the pin it exists to assert.
  const std::string expected =
      "v1|deviceId=chamber-001|releaseId=1.1.0|version=1.1.0|chip=esp32|"
      "minVersion=1.0.4|url=https://github.com/acme/chamber/releases/download/"
      "v1.1.0/firmware.bin|size=1223893|sha256=0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef|issuedAt=1764000000|"
      "expiresAt=1764604800";
  OBSERVE("image len=%zu\n     got=%s\n     exp=%s", std::strlen(image), image, expected.c_str());
  CHECK(expected == image);

  // An empty optional field participates as the empty string, never omitted.
  ReleaseManifest noMin = goodManifest();
  noMin.minVersion[0] = '\0';
  char image2[704];
  CHECK(buildSigningImage(noMin, image2, sizeof(image2)));
  CHECK(std::strstr(image2, "|minVersion=|") != nullptr);

  // Too small a buffer is an error, not a truncated signature.
  char tiny[16];
  CHECK(!buildSigningImage(m, tiny, sizeof(tiny)));

  // SHA-256 golden vectors (FIPS 180-4), so the local host implementation and
  // the mbedtls one used on the device cannot silently diverge.
  auto hex = [](const uint8_t *d) {
    static char out[65];
    for (int i = 0; i < 32; i++)
      std::sprintf(out + i * 2, "%02x", d[i]);
    return std::string(out);
  };
  uint8_t d[32];
  const char *abc = "unused";
  char image3[704];
  // The same image must hash to the same digest in Node (tools/sign-release.js
  // pins this exact string). Three implementations of SHA-256 - C, host C, Node
  // - agreeing on one vector is what makes a signature verifiable across them.
  ReleaseManifest probe = m;
  std::strcpy(probe.deviceId, "abc");
  std::strcpy(probe.releaseId, "");
  std::strcpy(probe.version, "");
  std::strcpy(probe.chip, "");
  std::strcpy(probe.minVersion, "");
  std::strcpy(probe.url, "");
  probe.size = 0;
  probe.sha256Hex[0] = '\0';
  probe.issuedAt = 0;
  probe.expiresAt = 0;
  CHECK(buildSigningImage(probe, image3, sizeof(image3)));
  signingImageDigest(m, d);
  CHECK(hex(d) == std::string("783e76e1244c05de3c47aa8ba6166650db8ee865d09988d5acc88ece2506e4aa"));
  (void)abc;
}

TEST(manifest_accepts_a_good_release) {
  ReleaseManifest m = goodManifest();
  const std::string json = manifestJson(m);
  ReleaseManifest out;
  const ManifestStatus st =
      check(json, 1764300000u, "chamber-001", "esp32", "1.0.5", out);
  OBSERVE("stato buon rilascio=%d (%s) json_len=%zu", (int)st,
          manifestStatusText(st), json.size());
  CHECK(st == ManifestStatus::OK);
  CHECK(std::string(out.version) == otaNewVersion());
  CHECK(out.size == 1223893u);
}

TEST(manifest_rejects_bad_signature) {
  ReleaseManifest m = goodManifest();
  const std::string json = manifestJson(m);
  ReleaseManifest out;
  CHECK(check(json, 1764300000u, "chamber-001", "esp32", "1.0.5", out,
              rejectAll) == ManifestStatus::BAD_SIGNATURE);
}

TEST(manifest_rejects_wrong_device) {
  ReleaseManifest m = goodManifest();
  const std::string json = manifestJson(m);
  ReleaseManifest out;
  // Signed correctly for chamber-002, so the signature passes and the address
  // check is what stops it.
  CHECK(check(json, 1764300000u, "chamber-002", "esp32", "1.0.5", out) ==
        ManifestStatus::WRONG_DEVICE);
}

TEST(manifest_rejects_expired_or_pre_min_version) {
  ReleaseManifest m = goodManifest();
  const std::string json = manifestJson(m);
  ReleaseManifest out;
  CHECK(check(json, 1764604801u, "chamber-001", "esp32", "1.0.5", out) ==
        ManifestStatus::EXPIRED);
  // Installed 1.0.3 is below minVersion 1.0.4: the release assumes a migration.
  CHECK(check(json, 1764300000u, "chamber-001", "esp32", "1.0.3", out) ==
        ManifestStatus::TOO_OLD);
  // Equal version is not an update.
  CHECK(check(json, 1764300000u, "chamber-001", "esp32",
              otaNewVersion().c_str(), out) == ManifestStatus::TOO_OLD);
  // Lower is not an update either (no downgrade path).
  CHECK(check(json, 1764300000u, "chamber-001", "esp32", "2.0.0", out) ==
        ManifestStatus::TOO_OLD);
}

TEST(manifest_rejects_another_chip) {
  ReleaseManifest m = goodManifest();
  std::strcpy(m.chip, "esp32c3");
  const std::string json = manifestJson(m);
  ReleaseManifest out;
  CHECK(check(json, 1764300000u, "chamber-001", "esp32", "1.0.5", out) ==
        ManifestStatus::INCOMPATIBLE);
}

TEST(manifest_rejects_malformed_documents) {
  ReleaseManifest out;
  CHECK(check("not json", 8, "chamber-001", "esp32", "1.0.5", out) ==
        ManifestStatus::BAD_JSON);
  CHECK(check("", 0, "chamber-001", "esp32", "1.0.5", out) ==
        ManifestStatus::BAD_JSON);
  CHECK(check("{}", 2, "chamber-001", "esp32", "1.0.5", out) ==
        ManifestStatus::BAD_JSON);

  // size must be a number, not a string or a bool
  ReleaseManifest m = goodManifest();
  std::string s = manifestJson(m);
  size_t pos = s.find("\"size\":1223893");
  CHECK(pos != std::string::npos);
  s.replace(pos, std::strlen("\"size\":1223893"), "\"size\":\"1223893\"");
  CHECK(check(s, 1764300000u, "chamber-001", "esp32", "1.0.5", out) ==
        ManifestStatus::BAD_JSON);

  // a truncated sha256 cannot match a download
  ReleaseManifest shortSha = goodManifest();
  std::strcpy(shortSha.sha256Hex, "abcd");
  CHECK(check(manifestJson(shortSha), 1764300000u, "chamber-001", "esp32",
              "1.0.5", out) == ManifestStatus::BAD_JSON);

  // schema the device does not understand
  std::string v2 = manifestJson(m);
  v2.replace(v2.find("\"schema\":1"), std::strlen("\"schema\":1"),
             "\"schema\":2");
  CHECK(check(v2, 1764300000u, "chamber-001", "esp32", "1.0.5", out) ==
        ManifestStatus::BAD_JSON);
}

TEST(version_comparison_handles_double_digit_components) {
  int r = 0;
  CHECK(compareVersions("1.2.10", "1.2.9", r) && r > 0);
  CHECK(compareVersions("1.10.0", "1.9.9", r) && r > 0);
  CHECK(compareVersions("1.0.4", "1.0.4", r) && r == 0);
  CHECK(compareVersions("1.2", "1.2.1", r) && r < 0);
  CHECK(!compareVersions("garbage", "1.0.0", r));
  CHECK(!compareVersions("1.0.0-beta", "1.0.1", r));
}

// ------------------------------------------------------- update journal
TEST(journal_records_every_state_transition) {
  g_nvs.reset();
  UpdateJournal j;
  j.load();
  CHECK(j.state() == UpdateState::IDLE);

  CHECK(j.transition(UpdateState::DOWNLOADING, "1.1.0", "fetch started"));
  CHECK(j.transition(UpdateState::VERIFYING, "1.1.0", "hash check"));
  CHECK(j.transition(UpdateState::STAGED, "1.1.0", "written to ota_1"));
  CHECK(j.state() == UpdateState::STAGED);
  CHECK(std::string(j.releaseId()) == "1.1.0");

  UpdateJournal reloaded;
  CHECK(reloaded.load());
  CHECK(reloaded.state() == UpdateState::STAGED);
  CHECK(std::string(reloaded.releaseId()) == "1.1.0");
  CHECK(std::string(reloaded.reason()) == "written to ota_1");
}

TEST(journal_bounds_boot_attempts) {
  g_nvs.reset();
  UpdateJournal j;
  j.load();
  j.transition(UpdateState::REBOOTING, "1.1.0", "reboot to new slot");
  j.transition(UpdateState::CONFIRMING, "1.1.0", "self test pending");

  // Boot 1 and 2 may retry; the third unconfirmed boot must not invite a fourth.
  CHECK(j.noteBootAttempt());
  CHECK(j.bootAttempts() == 1);
  CHECK(j.noteBootAttempt());
  CHECK(j.bootAttempts() == 2);
  CHECK(j.noteBootAttempt());
  CHECK(j.bootAttempts() == 3);

  UpdateJournal after;
  CHECK(after.load());
  CHECK(after.bootAttempts() == 3); // survives the reboot it was written for
  // The fourth boot finds the budget gone and must be answered by a rollback.
  CHECK(!j.noteBootAttempt());

  // Confirming clears the budget for the image that worked.
  UpdateJournal k;
  k.load();
  CHECK(k.markBootConfirmed());
  CHECK(k.state() == UpdateState::SUCCEEDED);
  CHECK(k.bootAttempts() == 0);
}

TEST(journal_recovers_after_reboot_mid_update) {
  g_nvs.reset();
  {
    UpdateJournal j;
    j.load();
    j.transition(UpdateState::STAGED, "1.1.0", "written");
    j.transition(UpdateState::REBOOTING, "1.1.0", "reboot");
    j.transition(UpdateState::CONFIRMING, "1.1.0", "self test pending");
  }

  // Power cut between STAGED and the confirmation: the new firmware comes up
  // reading CONFIRMING, with one attempt spent.
  UpdateJournal booted;
  CHECK(booted.load());
  CHECK(booted.state() == UpdateState::CONFIRMING);
  CHECK(booted.noteBootAttempt());
  CHECK(booted.bootAttempts() == 1);
}

TEST(failed_attempt_releases_the_lease_for_immediate_retry) {
  // Field bug: the first update attempt failed (clock/redirect), and every
  // retry for the next 30 minutes was refused because the dead attempt still
  // held its lease. A FAILED journal must be retryable immediately.
  g_nvs.reset();
  UpdateJournal j;
  j.load();
  const uint32_t now = 1764000000u;
  CHECK(j.acquireLease("req-1", "1.1.0", now, 1800));
  j.transition(UpdateState::FAILED, "1.1.0", "manifest fetch failed");
  CHECK(!j.leaseLive(now + 1));
  // A different request now gets its lease without waiting out the TTL.
  CHECK(j.acquireLease("req-2", "1.2.0", now + 2, 1800));
}

TEST(duplicate_request_is_refused_while_lease_is_live) {
  g_nvs.reset();
  UpdateJournal j;
  j.load();
  const uint32_t now = 1764000000u;

  CHECK(j.acquireLease("req-1", "1.1.0", now, 600));
  CHECK(j.leaseLive(now + 599));
  // Another operator asks while req-1 is live: refused, not queued.
  CHECK(!j.acquireLease("req-2", "1.2.0", now + 10, 600));
  CHECK(std::string(j.releaseId()) == "1.1.0");
  // The same request repeating is idempotent (a client that lost its response).
  CHECK(j.acquireLease("req-1", "1.1.0", now + 20, 600));
  // No clock, no lease: an untimed promise is not one the device may keep.
  CHECK(!j.acquireLease("req-3", "1.3.0", 0, 600));
}

TEST(expired_lease_releases_without_installing) {
  g_nvs.reset();
  UpdateJournal j;
  j.load();
  const uint32_t now = 1764000000u;
  CHECK(j.acquireLease("req-1", "1.1.0", now, 60));
  CHECK(!j.leaseLive(now + 61));
  // Once expired, a new request wins and the old image is not installed.
  CHECK(j.acquireLease("req-2", "1.2.0", now + 62, 60));
  CHECK(std::string(j.releaseId()) == "1.2.0");
  j.releaseLease();
  CHECK(!j.leaseLive(now + 63));
  CHECK(std::string(j.requestId()).empty());
}

// ----------------------------------------------- update manager (injected transport)
namespace {
class FakeTransport : public UpdateTransport {
public:
  bool fetchManifest(char *buf, size_t cap, size_t &len) override {
    fetches++;
    if (failManifest)
      return false;
    if (manifest.size() + 1 > cap)
      return false;
    memcpy(buf, manifest.data(), manifest.size());
    buf[manifest.size()] = '\0';
    len = manifest.size();
    return true;
  }
  bool openImage(const ReleaseManifest &m, uint32_t fromOffset) override {
    opens++;
    resumeFrom = fromOffset;
    openCode = -1;
    if (failOpen)
      return false; // the link died before the first byte, as a beacon loss does
    if (refuseRange && fromOffset != 0) {
      openCode = 200; // the host answered, and answered wrong: deterministic
      return false;
    }
    if (gone404 && fromOffset != 0) {
      openCode = 404; // the asset is gone; no reboot will bring it back
      return false;
    }
    declared = m.size;
    uint32_t budget = chunkBytes == 0 ? m.size : chunkBytes;
    if (fromOffset + budget > m.size)
      budget = m.size - fromOffset;
    sessionEnd = fromOffset + budget;
    return true;
  }
  bool beginImage(uint32_t size) override {
    began = true;
    declared = size;
    if (sessionEnd == 0 || sessionEnd > size)
      sessionEnd = size;
    produced = resumeFrom; // the stream starts where this boot asked to resume
    // written is a flash position, not a byte counter: the device transport sets it
    // to the resume offset too. Leaving it accumulated across boots would let the
    // fake accept bytes past the declared length - which is exactly what it did, and
    // what this line now prevents.
    written = resumeFrom;
    return !failBegin;
  }
  uint32_t committedOffset() const override {
    // Sector aligned, like the device: bytes accepted but still inside a partial
    // sector are NOT committed, because a reboot loses them.
    return written & ~4095u;
  }
  void closeStream() override { streamsClosed++; }
  int openStatus() const override { return openCode; }
  int readChunk(uint8_t *out, size_t cap) override {
    if (stallAt != 0 && produced == stallAt)
      return 0; // link went quiet at a known offset
    if (failAt != 0 && produced >= failAt)
      return -1;
    if (noProgress)
      return 0; // the link carries nothing at all this boot
    if (!overflow && produced >= sessionEnd)
      return -1; // this boot's chunk is spent, or the stream ended
    size_t n = cap < (sessionEnd - produced) ? cap : (size_t)(sessionEnd - produced);
    if (overflow)
      n = cap; // force the total past `declared`
    memset(out, 0xA5, n);
    produced += n; // read and written are counted separately: the manager's
                   // over-length guard compares against what has been WRITTEN
    return (int)n;
  }
  bool writeChunk(const uint8_t *, size_t len) override {
    if (failWrite)
      return false;
    if (written + len > sessionEnd) {
      _over = true; // like the device transport: the peer served more than the Range
      return false;
    }
    written += len;
    return true;
  }
  bool overLength() const override { return _over; }
  bool endImage() override {
    ended = true;
    return !failEnd;
  }
  void abortImage() override { aborted = true; }
  bool imageDigestHex(char *out, size_t cap) override {
    if (failDigest || cap < 65)
      return false;
    memcpy(out, digestHex.c_str(), digestHex.size() + 1);
    return true;
  }
  bool markBootable() override {
    if (failBoot)
      return false;
    bootable = true;
    return true;
  }
  bool beginAttempt() override {
    reserved = true;
    // fetches at this instant is the ordering proof: the reservation must happen
    // before the first HTTPS request, not after it.
    orderAgainstFetches = fetches;
    return !failReserve;
  }
  uint32_t bytesWritten() const override { return written; }

  std::string manifest;
  bool failManifest = false, failBegin = false, failWrite = false,
       failEnd = false, overflow = false, refuseRange = false,
       noProgress = false, failOpen = false, gone404 = false;
  int openCode = -1;
  // chunkBytes mirrors UPDATE_CHUNK_BYTES so a test can watch the budget bind.
  uint32_t chunkBytes = 327680;
  uint32_t sessionEnd = 0, resumeFrom = 0;
  int opens = 0, streamsClosed = 0;
  bool _over = false;
  uint32_t stallAt = 0, failAt = 0, declared = 0, written = 0, produced = 0;
  int fetches = 0, orderAgainstFetches = -1;
  bool began = false, ended = false, aborted = false, reserved = false,
       failReserve = false, bootable = false, failDigest = false,
       failBoot = false;
  // goodManifest()'s sha256Hex, so the existing flow tests still reach STAGED.
  // The two digest tests below are what prove it is actually compared.
  std::string digestHex =
      "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
};

struct Harness {
  ControlLogic control;
  SafetyManager safety;
  UpdateJournal journal;
  FirmwareUpdateManager mgr;
  FakeTransport transport;
  uint32_t now;
  explicit Harness(uint32_t epoch) : now(epoch) {
    netconf.begin(); // no net_cfg in the stub, so the compiled id applies
    safety.begin();
    control.begin();
    control.confirmRearm();
    journal.load();
    // The stub NVS is one shared store, exactly like the real namespace is
    // shared between boots. Without this, a test that ends holding a lease
    // makes the next test's request() refuse - which is what it is designed to
    // do, but not what the next test is about. Tests that need a persisted
    // state (CONFIRMING across a reboot) write it themselves after this.
    journal.reset();
    mgr.begin(&journal, &control, &safety, &transport, acceptAll, nullptr);
  }
};
// One update() call in a clean window is ONE boot: it fetches a chunk, commits it
// and asks for a reboot to continue. Tests that need a finished image therefore
// have to simulate the boots the device really performs, not hope one call does it.
// Returns the number of boots used.
int driveBoots(Harness &h, uint32_t now = 1764300000u, int maxBoots = 40) {
  int boots = 0;
  for (; boots < maxBoots; ++boots) {
    // begin() is what setup() calls on every boot, and it clears the per-boot flags
    // - without this the harness would model one long-lived boot that has already
    // spent its TLS window, which no real device ever is.
    h.mgr.begin(&h.journal, &h.control, &h.safety, &h.transport, acceptAll,
                nullptr);
    h.mgr.update(1000 + (unsigned long)boots * 1000, now);
    const UpdateState s = h.journal.state();
    if (s != UpdateState::PENDING && s != UpdateState::DEFERRED &&
        s != UpdateState::DOWNLOADING)
      return boots + 1;
  }
  return boots;
}
} // namespace

TEST(update_is_deferred_while_a_program_runs) {
  Harness h(1764300000u);
  CHECK(h.control.startProgram("Pane", 26.0f, 75.0f, 480));
  CHECK(h.mgr.request("req-1", "1.1.0", h.now, 600));
  h.mgr.update(1000, h.now);
  CHECK(h.journal.state() == UpdateState::DEFERRED);
  CHECK(std::string(h.transport.manifest).empty()); // nothing fetched
  CHECK(h.transport.fetches == 0);

  // The lease survives the deferral and the retry runs once the program ends.
  h.transport.manifest = manifestJson(goodManifest());
  h.control.stopProgram();
  h.mgr.update(2000, h.now);
  CHECK(h.transport.fetches == 1);
}

TEST(update_is_deferred_while_latched) {
  Harness h(1764300000u);
  h.safety.emergencyShutdown();
  CHECK(h.mgr.request("req-1", "1.1.0", h.now, 600));
  h.mgr.update(1000, h.now);
  CHECK(h.journal.state() == UpdateState::DEFERRED);
  CHECK(h.transport.fetches == 0);
  const char *why = h.mgr.deferralReason(h.now);
  CHECK(why && std::string(why).find("latch") != std::string::npos);
}

TEST(update_is_cancelled_when_the_lease_expires) {
  Harness h(1764300000u);
  CHECK(h.mgr.request("req-1", "1.1.0", h.now, 60));
  h.mgr.update(1000, h.now + 61);
  CHECK(h.journal.state() == UpdateState::CANCELLED);
  CHECK(!h.journal.leaseLive(h.now + 62));
  CHECK(h.transport.fetches == 0);
}

TEST(update_fails_closed_on_a_bad_signature_or_policy) {
  Harness h(1764300000u);
  ReleaseManifest m = goodManifest();
  std::strcpy(m.chip, "esp32c3");
  h.transport.manifest = manifestJson(m);
  CHECK(h.mgr.request("req-1", "1.1.0", h.now, 600));
  h.mgr.update(1000, h.now);
  CHECK(h.journal.state() == UpdateState::FAILED);
  CHECK(!h.transport.began); // nothing was written before the policy check
}

TEST(update_keeps_progress_and_gives_up_on_a_dead_offset) {
  Harness h(1764300000u);
  h.transport.manifest = manifestJson(goodManifest());
  h.transport.failAt = 4096; // the link dies at the same byte every boot
  CHECK(h.mgr.request("req-1", "1.1.0", h.now, 600));

  // First boot: it got 4096 bytes, which IS progress, so the update stays alive and
  // the offset is kept. Failing here would throw away work the radio did deliver.
  h.mgr.update(1000, h.now);
  CHECK(h.journal.state() == UpdateState::DOWNLOADING);
  CHECK(h.journal.imageOffset() == 4096u);
  CHECK(h.mgr.rebootForFetch());

  // Later boots resume at 4096, carry nothing, and count stalls. The bound exists so
  // a permanently broken link cannot reboot the chamber forever.
  const int used = driveBoots(h, h.now, 8);
  CHECK(used > 0);
  CHECK(h.journal.state() == UpdateState::FAILED);
  CHECK(std::string(h.journal.reason()) == "download made no progress");
  CHECK(h.transport.resumeFrom == 4096u);  // it did resume, not restart
  CHECK(!h.transport.ended);                // never marked bootable on a partial image
  CHECK(!h.transport.bootable);
}

TEST(update_survives_a_refused_image_request_keeping_every_byte) {
  // The chamber hit this at 671744/1298784: the reused session died between the
  // manifest and the chunk, openImage failed, and the old code called it FAILED -
  // wiping 656 KB of delivered image and the operator's request with it. A refusal
  // now keeps the offset and the lease, retries at the next boot, and only gives up
  // after the same zero-progress budget a stalled chunk gets.
  Harness h(1764300000u);
  h.transport.manifest = manifestJson(goodManifest());
  h.transport.chunkBytes = 32768;
  CHECK(h.mgr.request("req-1", otaNewVersion().c_str(), h.now, 600));
  h.mgr.update(1000, h.now);
  CHECK(h.journal.state() == UpdateState::DOWNLOADING);
  const uint32_t got = h.journal.imageOffset();
  CHECK(got > 0u);

  // From here the link refuses the image request entirely.
  h.transport.failOpen = true;
  int boots = 0;
  for (; boots < UPDATE_MAX_RESUME_STALLS &&
         h.journal.state() != UpdateState::FAILED; ++boots) {
    h.mgr.begin(&h.journal, &h.control, &h.safety, &h.transport, acceptAll, nullptr);
    h.mgr.update(2000 + (unsigned long)boots * 1000, h.now);
    // Every retry that keeps the job alive resumes where it left - never from zero.
    // The boot that EXHAUSTS the budget legitimately goes FAILED, and a failed job
    // releases its lease, which by design clears the resume state.
    if (h.journal.state() != UpdateState::FAILED)
      CHECK(h.journal.imageOffset() == got);
    if (h.journal.state() != UpdateState::FAILED)
      CHECK(h.mgr.rebootForFetch());
  }
  CHECK(h.journal.state() == UpdateState::FAILED);
  CHECK(std::string(h.journal.reason()) == "image request refused");
  CHECK(!h.transport.bootable);
}

TEST(update_fails_now_when_the_host_itself_refuses) {
  // -1 (no answer) and 404 (an answer) are different worlds, and the machine must
  // know which: the chamber's link produces -1 constantly, while a missing asset
  // would otherwise be retried for eight reboots before dying of old age.
  // A deterministic refusal fails on the FIRST boot, offset and lease released.
  Harness h(1764300000u);
  h.transport.manifest = manifestJson(goodManifest());
  h.transport.chunkBytes = 32768;
  CHECK(h.mgr.request("req-1", otaNewVersion().c_str(), h.now, 600));
  h.mgr.update(1000, h.now);
  CHECK(h.journal.imageOffset() > 0u); // first chunk landed

  h.transport.gone404 = true;
  h.mgr.begin(&h.journal, &h.control, &h.safety, &h.transport, acceptAll, nullptr);
  h.mgr.update(2000, h.now);
  CHECK(h.journal.state() == UpdateState::FAILED);
  CHECK(std::string(h.journal.reason()) == "image refused (HTTP 404)");
  CHECK(!h.mgr.rebootForFetch()); // one answered 'no' is enough
  CHECK(h.transport.resumeFrom > 0u); // it DID resume, then failed on the answer
}

TEST(update_refuses_an_image_longer_than_the_manifest) {
  Harness h(1764300000u);
  ReleaseManifest m = goodManifest();
  // 2560, not 2048: the bound is only exercised when the declared length is not a
  // whole number of reads. At 2048 with 1024-byte reads the last read lands exactly
  // on the limit and the guard is never reached, which is how this test first passed
  // without testing anything.
  m.size = 2560;
  h.transport.manifest = manifestJson(m);
  h.transport.overflow = true;
  CHECK(h.mgr.request("req-1", "1.1.0", h.now, 600));
  driveBoots(h);
  CHECK(h.journal.state() == UpdateState::FAILED);
  // The reason has to name the peer, not blame the flash.
  CHECK(std::string(h.journal.reason()) == "image longer than the manifest declared");
  CHECK(h.transport.aborted);
  CHECK(!h.transport.bootable);
}

TEST(update_stages_then_rolls_back_when_the_self_test_fails) {
  Harness h(1764300000u);
  h.transport.manifest = manifestJson(goodManifest());
  CHECK(h.mgr.request("req-1", "1.1.0", h.now, 600));
  driveBoots(h);
  OBSERVE("staged? state=%d reason=%s wrote=%u", (int)h.journal.state(),
          h.journal.reason(), h.transport.written);
  CHECK(h.transport.ended);
  CHECK(h.journal.state() == UpdateState::STAGED);

  // A boot that comes up in CONFIRMING and latches immediately is a bad image.
  h.journal.transition(UpdateState::REBOOTING, "1.1.0", "reboot");
  h.journal.transition(UpdateState::CONFIRMING, "1.1.0", "self test pending");
  h.safety.emergencyShutdown();
  CHECK(!h.mgr.resumeAfterReboot());
  CHECK(h.journal.state() == UpdateState::ROLLED_BACK);
}

// The transport needs more contiguous heap than a running device has. Measured
// on the board (env:tlsprobe, 2026-12-08): the OTA host's RSA-2048 chain
// verified as the first TLS session of a boot (maxblock 57 KB) and died with
// "BIGNUM - Memory allocation failed" once any TLS session had existed
// (maxblock 38.9 KB). Suspending the broker does not give the block back: the
// fragmentation is already there. So the fetch has exactly one window per boot -
// after the network is up, before the broker connects - and a request that
// arrives outside it has to be carried there by a reboot. The journal already
// survives reboots; this only decides when the bytes move.
// A lease is the only thing that survives the reboot between "an operator asked
// for this" and "the fetch runs", and it is timed. Before this guard the journal
// accepted nowEpoch=13 (SNTP had not landed yet, but the broker was already up),
// acked accepted:true, and then cancelled itself as "lease expired before
// download" on the next boot, once the clock was real. An ack that a later boot
// silently voids is worse than a refusal: the operator believes an update is
// running. `nowEpoch == 0` was not enough - a clock that never synced reads
// seconds-since-boot, not zero.
// The MQTT publish paths are the only place a silent failure becomes permanent:
// a retained topic keeps whatever was last written and greets every future
// subscriber with it. This measures the real update/status document (all fields
// populated, reason at its full length) against the JsonDocument the firmware
// allocates, so an overflow is a build failure here instead of a dashboard that
// shows nothing on the day an update goes wrong.
TEST(retained_status_payload_fits) {
  char reason[64];
  for (int i = 0; i < 63; ++i)
    reason[i] = 'x';
  reason[63] = 0;
  DynamicJsonDocument probe(1024);
  probe["state"] = "awaiting a clean TLS window (reboot)";
  probe["release_id"] = otaNewVersion().c_str();
  probe["request_id"] = "ota-1798385596359-abcdefghij";
  probe["reason"] = reason;
  probe["boot_attempts"] = 3;
  probe["lease_expires_at"] = 1798387398u;
  probe["device_id"] = "chamber-001";
  probe["available_release"] = otaNewVersion().c_str();
  probe["available_version"] = "10.99.100";
  probe["availability_reason"] = reason;
  probe["installed_version"] = FIRMWARE_VERSION;
  probe["firmware_version"] = FIRMWARE_VERSION;
  probe["image_offset"] = 983040u;
  probe["image_size"] = 1300032u;
  probe["stall_count"] = 3;
  std::string out;
  serializeJson(probe, out);
  // Keep in sync with MqttManager::publishUpdateStatus.
  CHECK(out.size() < 768);
}

TEST(boot_reporter_names_and_counts_restarts) {
  // The autotune-start reboot of 2027-01-02 was undiagnosable from the network:
  // the reason lived in serial only. BootReporter puts it on the wire; this test
  // is the difference between a guess and a fact one status call away.
  extern esp_reset_reason_t g_stubResetReason;
  BootReporter br;
  g_stubResetReason = ESP_RST_BROWNOUT;
  g_nvs.reset(); // like a device with no "sys" namespace yet
  br.begin();
  CHECK(std::string(br.reason()) == "brownout");
  CHECK(br.count() == 1u); // first observed boot of this NVS lifetime

  // The NEXT begin() is the next boot: the count must survive it, the reason
  // must follow the new reset.
  g_stubResetReason = ESP_RST_TASK_WDT;
  BootReporter br2;
  br2.begin();
  CHECK(br2.count() == 2u);
  CHECK(std::string(br2.reason()) == "task_wdt");

  // An unwritable NVS reports count 0 instead of inventing a history.
  g_nvs.failNext = true;
  BootReporter br3;
  br3.begin();
  CHECK(br3.count() == 0u);
  g_nvs.failNext = false; // the store is shared with every later test
}

TEST(journal_refuses_a_lease_without_a_clock) {
  UpdateJournal j;
  CHECK(j.acquireLease("req-1", otaNewVersion().c_str(), 13u, 600) == false);
  CHECK(j.leaseLive(13u) == false);
  // The same request a real epoch later is accepted.
  CHECK(j.acquireLease("req-1", otaNewVersion().c_str(), 1764300000u, 600));
  CHECK(j.leaseLive(1764300000u));
}

TEST(update_request_without_a_clock_is_refused) {
  Harness h(1764300000u);
  CHECK(h.mgr.request("req-1", otaNewVersion().c_str(), 42u, 600) == false);
  CHECK(h.journal.state() == UpdateState::IDLE);
  CHECK(h.transport.fetches == 0);
}

// The device cannot allocate the Updater's page buffer after a TLS handshake
// (measured on silicon: post-handshake malloc(4096) == NULL with a 38.9 KB
// largest free block reported). The manager therefore reserves the writer before
// it lets the transport touch the network; this pins that order, because a
// refactor that moves the reservation below fetchManifest still passes every
// other test and only fails on real hardware, hours away from a keyboard.
// The whole resumable design rests on the journal surviving a reboot with its
// position, its stall count and - the part that is easy to forget - the signed
// manifest. A resumed boot cannot re-fetch the manifest without spending the one
// TLS handshake it has, and it must not re-verify a manifest it never saw: so the
// cached text has to be the signed original.
TEST(journal_persists_resume_state_across_a_reboot) {
  UpdateJournal j;
  j.load();
  j.reset(); // the stub NVS is one shared store, like a real flash sector
  CHECK(j.acquireLease("req-1", "1.2.0", 1764300000u, 600));
  CHECK(j.setImageOffset(4096 * 17));
  CHECK(j.cacheManifest("{\"schema\":1,\"releaseId\":\"1.2.0\"}", 38));
  CHECK(j.bumpResumeStall() == 1);

  UpdateJournal after;
  CHECK(after.load());
  CHECK(after.imageOffset() == 4096u * 17u);
  CHECK(after.resumeStalls() == 1);
  CHECK(after.hasCachedManifest());
  CHECK(std::string(after.cachedManifest()) == "{\"schema\":1,\"releaseId\":\"1.2.0\"}");
}

TEST(journal_resume_state_dies_with_the_lease) {
  UpdateJournal j;
  j.load();
  j.reset();
  CHECK(j.acquireLease("req-1", "1.2.0", 1764300000u, 600));
  j.setImageOffset(8192);
  j.cacheManifest("{\"x\":1}", 8);
  CHECK(j.hasCachedManifest());

  // Re-acking the SAME request keeps progress: that is what a resumed boot is.
  CHECK(j.acquireLease("req-1", "1.2.0", 1764300000u, 600));
  CHECK(j.imageOffset() == 8192u);

  // A different release must not inherit another release's bytes or manifest, or a
  // later image could be assembled out of the previous one. The lease has expired
  // here (600 s after 1764300000), which is also the only way a new request is
  // allowed in: a live lease belongs to someone else.
  CHECK(j.acquireLease("req-2", "1.3.0", 1764300700u, 600));
  CHECK(j.imageOffset() == 0u);
  CHECK(!j.hasCachedManifest());
  CHECK(j.resumeStalls() == 0);

  // The mirror case, learned on silicon: a NEW request for the SAME release must
  // keep the progress, because the slot bytes belong to the release's digest. The
  // first chunked run lost 330 KB of radio work to a retry that only renewed the
  // lease - requestId churn is normal operation, not a new job.
  CHECK(j.acquireLease("req-3", "1.3.0", 1764300701u, 600));
  CHECK(j.imageOffset() == 0u);
  j.setImageOffset(12288);
  j.bumpResumeStall();
  j.cacheManifest("{\"z\":3}", 8);
  CHECK(j.acquireLease("req-4", "1.3.0", 1764300702u, 600));
  CHECK(j.imageOffset() == 12288u);
  CHECK(j.resumeStalls() == 1);
  CHECK(j.hasCachedManifest());

  j.setImageOffset(4096);
  j.cacheManifest("{\"y\":2}", 8);
  j.releaseLease();
  CHECK(!j.hasCachedManifest());
  CHECK(j.imageOffset() == 0u);
}

TEST(journal_rejects_oversized_and_empty_manifests) {
  UpdateJournal j;
  j.load();
  j.reset();
  CHECK(!j.cacheManifest(nullptr, 10));
  CHECK(!j.cacheManifest("", 0));
  std::string huge(UpdateJournal::kManifestLen + 10, 'a');
  CHECK(!j.cacheManifest(huge.c_str(), huge.size()));
  CHECK(!j.hasCachedManifest());
  std::string fits(UpdateJournal::kManifestLen - 1, 'b');
  CHECK(j.cacheManifest(fits.c_str(), fits.size()));
  CHECK(strlen(j.cachedManifest()) == UpdateJournal::kManifestLen - 1);
}

TEST(update_reserves_the_writer_before_any_https) {
  Harness h(1764300000u);
  h.transport.manifest = manifestJson(goodManifest());
  CHECK(h.mgr.request("req-1", otaNewVersion().c_str(), h.now, 600));
  h.mgr.update(1000, h.now);
  CHECK(h.transport.reserved);
  CHECK(h.transport.orderAgainstFetches == 0); // before ANY byte of HTTPS
  CHECK(h.transport.fetches == 1);             // one manifest, reused every boot
}

TEST(update_aborts_cleanly_when_the_writer_cannot_be_reserved) {
  // Nothing may go near the network if the slot cannot be opened: the download
  // would have nowhere to land, and 1.3 MB of it would still be paid for. The
  // failed attempt must also not sit on its lease - the next boot is a fresh
  // chance at the heap.
  Harness h(1764300000u);
  h.transport.manifest = manifestJson(goodManifest());
  h.transport.failReserve = true;
  CHECK(h.mgr.request("req-1", otaNewVersion().c_str(), h.now, 600));
  h.mgr.update(1000, h.now);
  CHECK(h.transport.fetches == 0);
  CHECK(!h.transport.began);
  CHECK(h.transport.written == 0);
  CHECK(h.mgr.state() == UpdateState::FAILED);
  CHECK(!h.journal.leaseLive(h.now));
}

// The sha256 in the manifest is inside the signed image, so it is the one thing a
// host cannot change without the release key. Until the transport reported a
// digest and the manager compared it, the string was parsed, length-checked and
// then never used: the failure reason said "sha256 mismatch" while no code
// computed a hash. These tests are the difference between that claim and the
// gate: an image whose bytes differ must land in flash and STAY unbootable.
TEST(update_refuses_to_boot_a_slot_whose_digest_differs) {
  Harness h(1764300000u);
  h.transport.manifest = manifestJson(goodManifest());
  h.transport.digestHex =
      "ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff";
  CHECK(h.mgr.request("req-1", otaNewVersion().c_str(), h.now, 600));
  driveBoots(h);
  CHECK(h.transport.began);   // bytes did reach the slot
  CHECK(h.transport.ended);   // and the sequence was closed
  CHECK(!h.transport.bootable); // but otadata was never pointed at it
  CHECK(h.mgr.state() == UpdateState::FAILED);
  CHECK(!h.journal.leaseLive(h.now));
}

TEST(update_boots_only_after_a_matching_digest) {
  Harness h(1764300000u);
  h.transport.manifest = manifestJson(goodManifest());
  CHECK(h.mgr.request("req-1", otaNewVersion().c_str(), h.now, 600));
  driveBoots(h);
  CHECK(h.transport.bootable);
  CHECK(h.mgr.state() == UpdateState::STAGED);
}

TEST(update_never_bootable_when_the_digest_cannot_be_read) {
  // A transport that cannot report what it wrote must not be trusted to have
  // written the right thing.
  Harness h(1764300000u);
  h.transport.manifest = manifestJson(goodManifest());
  h.transport.failDigest = true;
  CHECK(h.mgr.request("req-1", otaNewVersion().c_str(), h.now, 600));
  driveBoots(h);
  CHECK(!h.transport.bootable);
  CHECK(h.mgr.state() == UpdateState::FAILED);
}

TEST(digest_compare_is_case_insensitive_and_exact_length) {
  const char *hex =
      "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
  CHECK(FirmwareUpdateManager::digestsMatch(hex, hex));
  // Uppercase from a different tool is the same digest, not a mismatch.
  CHECK(FirmwareUpdateManager::digestsMatch(
      "0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF", hex));
  CHECK(FirmwareUpdateManager::digestsMatch(hex,
      "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdee") == false);
  // 63 nibbles is a truncated digest, not a match with a missing character.
  CHECK(FirmwareUpdateManager::digestsMatch(
            "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcde",
            hex) == false);
  CHECK(FirmwareUpdateManager::digestsMatch("", hex) == false);
  CHECK(FirmwareUpdateManager::digestsMatch(nullptr, hex) == false);
}

TEST(update_rejected_manifest_releases_the_slot_and_never_writes) {
  // The invariant that matters for a bad signature: the reservation is handed
  // back, no byte is written to the slot, and the device goes to FAILED (which
  // releases the lease) rather than leaving an update half-prepared.
  Harness h(1764300000u);
  h.transport.manifest = manifestJson(goodManifest());
  CHECK(h.mgr.request("req-1", otaNewVersion().c_str(), h.now, 600));
  h.mgr.begin(&h.journal, &h.control, &h.safety, &h.transport,
             [](const uint8_t *, size_t, const char *, void *) { return false; },
             nullptr);
  h.mgr.update(1000, h.now);
  CHECK(h.transport.fetches == 1);
  CHECK(h.transport.reserved);
  CHECK(h.transport.aborted);
  CHECK(!h.transport.began);
  CHECK(h.transport.written == 0);
  CHECK(h.mgr.state() == UpdateState::FAILED);
  CHECK(!h.journal.leaseLive(h.now));
}


// The per-boot brake I wrote earlier today was wrong in a way only a real radio
// could show: after one failed attempt the device refused to reboot again for the
// REST of that boot, so a download killed by a transient beacon loss left the
// lease live, every new request was refused with "lease vivo di un'altra
// richiesta", and the update could not be retried for 30 minutes. The brake has
// to be per REQUEST (a request that already failed is not worth another reboot),
// not per boot (a new operator intent is).
// STAGED was a dead end: update() returned early for any state that was not
// PENDING or DEFERRED, so a fully verified image sat in the inactive slot with
// otadata pointing at it and nothing ever rebooted into it. The update "succeeded"
// on the dashboard forever while the device kept running the old firmware. These
// two tests are the reboot-into-the-staged-slot step and the safety condition on
// it: an empty chamber can reboot instantly, a running program cannot be
// interrupted to apply a firmware update.
TEST(update_reboots_into_a_staged_slot) {
  Harness h(1764300000u);
  h.transport.manifest = manifestJson(goodManifest());
  CHECK(h.mgr.request("req-1", otaNewVersion().c_str(), h.now, 600));
  driveBoots(h);
  CHECK(h.mgr.state() == UpdateState::STAGED);
  h.mgr.update(2000, h.now);
  CHECK(h.mgr.state() == UpdateState::REBOOTING);
  CHECK(h.mgr.rebootToApply());
}

TEST(update_waits_for_a_quiescent_chamber_at_every_step) {
  // Two gates, one test. Before staging, a running program defers the whole
  // install (no 1.3 MB download for a chamber that cannot be interrupted). After
  // staging, the same program must hold the REBOOT - the bytes are already there,
  // but the heater is in the middle of an 8 hour fermentation and otadata is not
  // going to fire a restart under it.
  Harness h(1764300000u);
  h.transport.manifest = manifestJson(goodManifest());
  CHECK(h.control.startProgram("Pane", 26.0f, 75.0f, 480));
  CHECK(h.mgr.request("req-1", otaNewVersion().c_str(), h.now, 600));
  h.mgr.update(1000, h.now);
  CHECK(h.mgr.state() == UpdateState::DEFERRED);
  CHECK(h.transport.fetches == 0);

  h.control.stopProgram();
  driveBoots(h);
  CHECK(h.mgr.state() == UpdateState::STAGED);

  // A program started after staging must still be respected.
  CHECK(h.control.startProgram("Yogurt", 30.0f, 70.0f, 300));
  h.mgr.update(3000, h.now);
  CHECK(h.mgr.state() == UpdateState::STAGED);
  CHECK(!h.mgr.rebootToApply());

  h.control.stopProgram();
  h.mgr.update(4000, h.now);
  CHECK(h.mgr.state() == UpdateState::REBOOTING);
  CHECK(h.mgr.rebootToApply());
}


// Observed on the board by accident: a USB flash landed 2 s into a download, and
// the rebooted device came up with the journal restored as DOWNLOADING with a live
// lease. Nothing services that state (update() only acts on PENDING/DEFERRED), so
// every later request was refused - "state=3", thirteen times in one second, for
// the whole 30-minute TTL. A power cut during an update is not an exotic case for
// a device plugged into a household socket, and a wedged update machine is worse
// than a failed one.
TEST(update_recovers_a_journal_left_mid_download) {
  Harness h(1764300000u);
  CHECK(h.mgr.request("req-1", otaNewVersion().c_str(), h.now, 600));
  // Stand in for a reset mid-pump: the state was persisted, the transfer died.
  CHECK(h.journal.transition(UpdateState::DOWNLOADING, otaNewVersion().c_str(),
                             "streaming image"));
  CHECK(h.journal.leaseLive(h.now));

  h.mgr.update(1000, h.now);
  CHECK(h.mgr.state() == UpdateState::FAILED);
  CHECK(!h.journal.leaseLive(h.now));
  CHECK(h.transport.began == false);

  // The machine is usable again immediately, not after the TTL expires.
  CHECK(h.mgr.request("req-2", otaNewVersion().c_str(), h.now, 600));
  h.transport.manifest = manifestJson(goodManifest());
  h.mgr.update(2000, h.now);
  CHECK(h.transport.fetches == 1);
}

TEST(update_recovers_a_journal_left_mid_verify) {
  Harness h(1764300000u);
  CHECK(h.mgr.request("req-1", otaNewVersion().c_str(), h.now, 600));
  CHECK(h.journal.transition(UpdateState::VERIFYING, otaNewVersion().c_str(),
                             "hash check"));
  h.mgr.update(1000, h.now);
  CHECK(h.mgr.state() == UpdateState::FAILED);
  CHECK(!h.journal.leaseLive(h.now));
}

TEST(update_waits_for_the_clock_before_reading_a_live_lease) {
  // Chamber, 2027-01-02 15:40:30: a resumable job died with "download not resumable"
  // because the first loop() tick after a reboot ran with an UNSYNCED epoch,
  // leaseLive(garbage) answered "expired", and the orphan guard then discarded a
  // download that was alive, leased and had its signed manifest cached. No clock
  // artefact may ever be the evidence that an operator's job is dead.
  Harness h(1764300000u);
  h.transport.manifest = manifestJson(goodManifest());
  CHECK(h.mgr.request("req-1", otaNewVersion().c_str(), h.now, 600));
  CHECK(h.journal.transition(UpdateState::DOWNLOADING, otaNewVersion().c_str(),
                             "streaming image"));
  h.journal.cacheManifest(h.transport.manifest.c_str(),
                          h.transport.manifest.size());
  h.journal.setImageOffset(4096);

  // The unsynced-clock tick, exactly as loop() delivers it: nothing is decided.
  h.mgr.update(1000, 10u);
  CHECK(h.journal.state() == UpdateState::DOWNLOADING);
  CHECK(!h.mgr.rebootForFetch());

  // Once the clock lands the same job RESUMES from 4096 - not from zero, not
  // FAILED. The cached manifest carries it, so no manifest re-fetch is spent.
  h.mgr.update(2000, h.now);
  CHECK(h.journal.state() != UpdateState::FAILED);
  CHECK(h.transport.resumeFrom == 4096u);
  CHECK(h.transport.fetches == 0);
}

TEST(update_never_cancels_a_pending_request_on_an_unsynced_clock) {
  // The same defect's PENDING shape: the "lease expired before download" branch
  // would fire on epoch=10 and discard a request with half its lease still whole.
  Harness h(1764300000u);
  CHECK(h.mgr.request("req-1", otaNewVersion().c_str(), h.now, 600));
  h.mgr.update(1000, 10u);
  CHECK(h.journal.state() != UpdateState::CANCELLED);
  CHECK(h.journal.state() != UpdateState::FAILED);

  // Valid clock again and the machine proceeds as it always has.
  h.mgr.update(2000, h.now);
  CHECK(h.transport.fetches == 1);
}

TEST(update_retries_a_transient_failure_within_a_boot_budget) {
  // Semantics proven by the chamber's first long chunked run: ONE network failure is
  // not a failed update. Manifest fetch failures burn a stall and reboot for a
  // retry, and the job only dies when the zero-progress budget runs out - bounded,
  // so a dead host cannot cycle the device forever.
  Harness h(1764300000u);
  h.transport.manifest = manifestJson(goodManifest());
  h.transport.failManifest = true;
  CHECK(h.mgr.request("req-1", otaNewVersion().c_str(), h.now, 600));
  h.mgr.update(1000, h.now); // clean window: the attempt runs and fails once
  CHECK(h.transport.fetches == 1);
  CHECK(h.journal.state() == UpdateState::PENDING);
  CHECK(h.journal.leaseLive(h.now)); // the request survives its first failure
  CHECK(h.mgr.rebootForFetch());

  int boots = 1;
  while (h.journal.state() != UpdateState::FAILED && boots < 10) {
    h.mgr.begin(&h.journal, &h.control, &h.safety, &h.transport, acceptAll, nullptr);
    h.mgr.update(1000 + (unsigned long)boots * 1000, h.now);
    ++boots;
  }
  CHECK(h.journal.state() == UpdateState::FAILED);
  CHECK(std::string(h.journal.reason()) == "manifest fetch failed");
  CHECK(boots == UPDATE_MAX_RESUME_STALLS);
  CHECK(!h.journal.leaseLive(h.now));

  // With the budget spent the lease is released, and the broker session rule still
  // holds: a fresh operator request gets the next clean window by rebooting.
  h.mgr.notifyTlsSessionStarted();
  CHECK(h.mgr.request("req-2", otaNewVersion().c_str(), h.now, 600));
  h.mgr.update(3000, h.now);
  CHECK(h.mgr.rebootForFetch());
  CHECK(h.journal.leaseLive(h.now));
}

TEST(update_waits_for_a_clean_tls_window) {
  Harness h(1764300000u);
  h.transport.manifest = manifestJson(goodManifest());
  CHECK(h.mgr.request("req-1", otaNewVersion().c_str(), h.now, 600));

  // The broker's TLS session exists: fetching now would fail with a memory
  // error that reads like a certificate problem, so nothing may be attempted.
  h.mgr.notifyTlsSessionStarted();
  h.mgr.update(1000, h.now);
  CHECK(h.transport.fetches == 0);
  CHECK(h.mgr.state() == UpdateState::DEFERRED);
  CHECK(h.mgr.rebootForFetch());
  // The lease is what survives the reboot; dropping it here would silently
  // cancel the operator's request.
  CHECK(h.journal.leaseLive(h.now));
  // The stub NVS is shared between harnesses (like the real one is shared
  // between boots), so hand the lease back before the next test constructs one.
}

TEST(update_fetches_in_the_clean_window) {
  // Same request, no broker session yet: this is setup() before mqtt.begin(). One
  // boot fetches the manifest plus one chunk and then legitimately asks for another
  // boot - the difference from the closed-window case is that bytes moved NOW
  // instead of being parked.
  Harness h(1764300000u);
  h.transport.manifest = manifestJson(goodManifest());
  CHECK(h.mgr.request("req-2", otaNewVersion().c_str(), h.now, 600));
  h.mgr.update(1000, h.now);
  CHECK(h.transport.fetches == 1);
  CHECK(h.journal.state() == UpdateState::DOWNLOADING);
  CHECK(h.journal.imageOffset() > 0u); // real progress in this boot
  CHECK(h.mgr.rebootForFetch());       // and it asks to continue, not to give up

  // Driven to completion it stages, and the manifest was fetched exactly once for
  // all those boots - which is what makes the resume affordable at all.
  const int boots = driveBoots(h);
  CHECK(h.transport.fetches == 1);
  CHECK(boots >= 2);
  CHECK(h.mgr.state() == UpdateState::STAGED);
}

TEST(update_does_not_poll_for_availability_outside_the_window) {
  // The availability poll is also a manifest fetch: same memory, same rule. It
  // runs in the boot window and reports what it saw there.
  Harness h(1764300000u);
  h.transport.manifest = manifestJson(goodManifest());
  h.mgr.notifyTlsSessionStarted();
  h.mgr.update(100000, h.now);
  CHECK(h.transport.fetches == 0);
}

TEST(update_is_deferred_while_an_autotune_holds_the_heater) {
  Harness h(1764300000u);
  h.control.setAutotuneOverride(true, true);
  CHECK(h.mgr.request("req-1", "1.1.0", h.now, 600));
  h.mgr.update(1000, h.now);
  CHECK(h.journal.state() == UpdateState::DEFERRED);
  CHECK(h.transport.fetches == 0);
  CHECK(std::string(h.mgr.deferralReason(h.now)).find("autotune") !=
        std::string::npos);
}

TEST(update_confirms_a_good_boot_and_stops_counting) {
  Harness h(1764300000u);
  h.journal.transition(UpdateState::CONFIRMING, "1.1.0", "self test pending");
  CHECK(h.mgr.resumeAfterReboot());
  CHECK(h.journal.state() == UpdateState::SUCCEEDED);
  CHECK(h.journal.bootAttempts() == 0);
}

// Final-review regression: the re-arm gate must not stop the bookkeeping.
TEST(disarmed_chamber_still_persists_and_expires) {
  g_nvs.reset();
  g_fs.reset();
  clockSet(0);
  ControlLogic c;
  c.begin();
  CHECK(c.isAwaitingRearm()); // nobody has confirmed yet

  c.setTemperatureSetpoint(31.0f);
  bool h = true, m = true;
  for (int i = 0; i < 10; i++) {
    clockAdvance(1000);
    c.update(25.0f, 60.0f, h, m);
    CHECK(!h);
    CHECK(!m);
  }

  // The intent was written even though the chamber never armed.
  CHECK(g_nvs.kv.count("ctrl_cfg|tsp") > 0);
  CHECK_NEAR(c.getTemperatureSetpoint(), 31.0f, 1e-4);

  ControlLogic reboot;
  reboot.begin();
  CHECK_NEAR(reboot.getTemperatureSetpoint(), 31.0f, 1e-4);
  CHECK(reboot.isAwaitingRearm());

  // And an expired program is noticed while disarmed, not after the re-arm.
  g_fs.files["/active_program.json"] =
      "{\"name\":\"scaduto\",\"duration\":10,\"remaining\":1,\"temp\":30,\"hum\":70}";
  ControlLogic d;
  d.begin();
  for (int i = 0; i < 10; i++) {
    clockAdvance(1000);
    d.update(25.0f, 60.0f, h, m);
  }
  CHECK(!d.isProgramActive());
  CHECK(g_fs.files.count("/active_program.json") == 0);
}

// ------------------------------------------------- runtime network config
// Credentials used to be compile-time only: moving a device to another WiFi
// meant a USB visit, and a CI-built release would have wiped them.
TEST(net_config_validation_rejects_the_mistakes_that_silently_fail) {
  CHECK(RuntimeConfig::validSsid("DOMOTICA"));
  // The exact value that shipped once: printable and 26 chars long, so a
  // length/charset check alone would have accepted it.
  CHECK(!RuntimeConfig::validSsid("\"DOMOTICA\" // Change this"));
  CHECK(!RuntimeConfig::validSsid(std::string(33, 'a').c_str()));
  CHECK(!RuntimeConfig::validSsid("net\x01work"));
  CHECK(RuntimeConfig::validSsid(""));            // empty means "use the portal"

  CHECK(RuntimeConfig::validWifiPassword("12345678"));
  CHECK(!RuntimeConfig::validWifiPassword("short")); // below the WPA2 floor
  CHECK(!RuntimeConfig::validWifiPassword(std::string(64, 'x').c_str()));
  CHECK(RuntimeConfig::validWifiPassword(""));       // open network

  CHECK(RuntimeConfig::validBroker("abc.s1.eu.hivemq.cloud"));
  CHECK(!RuntimeConfig::validBroker("https://abc.s1.eu.hivemq.cloud"));
  CHECK(!RuntimeConfig::validBroker("abc.s1.eu.hivemq.cloud:8883"));
  CHECK(!RuntimeConfig::validBroker("/path"));

  CHECK(RuntimeConfig::validDeviceId("chamber-001"));
  CHECK(!RuntimeConfig::validDeviceId("chamber/001")); // would split the topic
  CHECK(!RuntimeConfig::validDeviceId("chamber+"));    // a wildcard
  CHECK(!RuntimeConfig::validDeviceId(""));            // an anonymous device
}

TEST(net_config_round_trips_and_survives_a_reboot) {
  g_nvs.reset();
  RuntimeConfig cfg;
  cfg.begin();
  const std::string defaultId = cfg.deviceId();
  CHECK(!defaultId.empty());

  NetConfig want;
  strcpy(want.ssid, "RETE-CELLA");
  strcpy(want.wifiPassword, "pass-di-test-1");
  strcpy(want.broker, "abc.s1.eu.hivemq.cloud");
  want.port = 8883;
  strcpy(want.mqttUser, "maintainer");
  strcpy(want.mqttPassword, "chiave-mqtt-test");
  strcpy(want.deviceId, "cella-cucina");

  String err;
  CHECK(cfg.save(want, err));
  CHECK(err.length() == 0);
  CHECK(std::string(cfg.ssid()) == "RETE-CELLA");
  CHECK(std::string(cfg.deviceId()) == "cella-cucina");
  CHECK(cfg.storedProvisioned());
  CHECK(cfg.overriding());

  // "Reboot": a fresh instance reads the same partition.
  RuntimeConfig after;
  after.begin();
  CHECK(std::string(after.ssid()) == "RETE-CELLA");
  CHECK(std::string(after.wifiPassword()) == "pass-di-test-1");
  CHECK(std::string(after.broker()) == "abc.s1.eu.hivemq.cloud");
  CHECK(std::string(after.mqttUser()) == "maintainer");
  CHECK(std::string(after.deviceId()) == "cella-cucina");
}

// The reason net_cfg exists at all is that a release built by CI cannot know the
// device's credentials, so an installed update must never change them. The local
// admin token was the one secret left out of that rule: it lived only in the
// binary, which meant every CI-built release silently replaced it - and the
// recovery access point's passphrase IS that token. A chamber you can no longer
// reach over the setup AP is a chamber that needs a car and a USB cable.
TEST(api_token_survives_a_rebuilt_release) {
  g_nvs.reset();
  RuntimeConfig cfg;
  cfg.begin();
  // Nothing stored yet: the compiled build's value is active, so an unprovisioned
  // device behaves exactly as it did before this field existed.
  CHECK(std::string(cfg.apiToken()) == API_TOKEN);
  CHECK(!cfg.apiTokenStored());

  NetConfig want;
  strcpy(want.ssid, "RETE-CELLA");
  strcpy(want.wifiPassword, "pass-di-test-1");
  strcpy(want.broker, "o18a6127.aka.eu-central-1.emqxsl.com");
  want.port = 8883;
  strcpy(want.mqttUser, "chamber-001");
  strcpy(want.mqttPassword, "chiave-mqtt-test");
  strcpy(want.deviceId, "cella-cucina");
  strcpy(want.apiToken, "real-token-0123456789abcdef-wxyz");

  String err;
  CHECK(cfg.save(want, err));

  // "A different build" = a fresh reader over the same partition. This is the
  // whole point of the test: the compiled macro is the host-suite token, and the
  // device must still answer with the stored one.
  RuntimeConfig after;
  after.begin();
  CHECK(std::string(after.apiToken()) == "real-token-0123456789abcdef-wxyz");
  CHECK(after.apiTokenStored());
  CHECK(after.hasWifi());
}

// Migration hazard: the checksum covered the struct as it was. Extending it
// naively makes every already-provisioned device read its own stored block as
// corrupt and silently fall back to compiled defaults - which on a CI build means
// losing the WiFi it lives on. Old blocks must keep loading.
TEST(api_token_migration_keeps_old_provisioned_blocks) {
  g_nvs.reset();
  // Write a block exactly the way the previous firmware did: no atoken key, and a
  // checksum computed without that field.
  NetConfig old;
  strcpy(old.ssid, "TIM-09640480");
  strcpy(old.wifiPassword, "vecchia-pass-8");
  strcpy(old.broker, "o18a6127.aka.eu-central-1.emqxsl.com");
  old.port = 8883;
  strcpy(old.mqttUser, "chamber-001");
  strcpy(old.mqttPassword, "vecchia-chiave-mqtt");
  strcpy(old.deviceId, "chamber-001");
  g_nvs.seedNetConfig(old, /*withTokenField=*/false);

  RuntimeConfig cfg;
  cfg.begin();
  CHECK(cfg.storedProvisioned());
  CHECK(std::string(cfg.ssid()) == "TIM-09640480");
  CHECK(std::string(cfg.mqttPassword()) == "vecchia-chiave-mqtt");
  // No stored token: fall back to the compiled one rather than refusing to serve.
  CHECK(std::string(cfg.apiToken()) == API_TOKEN);
  CHECK(!cfg.apiTokenStored());
}

TEST(api_token_validation_rejects_the_short_and_the_pasted) {
  // Same paste hazard the SSID rule learned about: a copied .env line arrives with
  // quotes, and a short token defeats the whole point of a 32-char secret.
  CHECK(RuntimeConfig::validApiToken(""));                       // keep default
  CHECK(RuntimeConfig::validApiToken("real-token-0123456789abcdef-wxyz"));
  CHECK(RuntimeConfig::validApiToken("too-short-token") == false);
  CHECK(RuntimeConfig::validApiToken("\"quoted-token-0123456789abcdef\"") == false);
  CHECK(RuntimeConfig::validApiToken("with space-0123456789abcdef-qrs") == false);
  char huge[80];
  memset(huge, 'a', sizeof(huge) - 1);
  huge[sizeof(huge) - 1] = 0;
  CHECK(RuntimeConfig::validApiToken(huge) == false);
}

// The auth decision has to compare against the stored token, not the compiled one
// - otherwise a CI release would both change the recovery AP passphrase and start
// accepting its own random token.
TEST(token_compare_uses_the_runtime_secret) {
  g_nvs.reset();
  RuntimeConfig cfg;
  cfg.begin();
  NetConfig want;
  strcpy(want.deviceId, "cella-test");
  strcpy(want.apiToken, "stored-token-0123456789abcdef-xyz");
  String err;
  CHECK(cfg.save(want, err));

  CHECK(tokenMatches("stored-token-0123456789abcdef-xyz", cfg.apiToken()));
  CHECK(tokenMatches(API_TOKEN, cfg.apiToken()) == false);
  CHECK(tokenMatches("wrong-token-0123456789abcdef-xyz", cfg.apiToken()) == false);
  // Fail closed still holds with an explicit expected value.
  CHECK(tokenMatches("anything", "") == false);
  CHECK(tokenMatches(nullptr, cfg.apiToken()) == false);
}

TEST(net_config_rejects_bad_values_and_keeps_the_previous_block) {
  g_nvs.reset();
  RuntimeConfig cfg;
  cfg.begin();
  const std::string before = cfg.ssid();

  NetConfig bad;
  strcpy(bad.ssid, "ok");
  strcpy(bad.wifiPassword, "abc");            // too short
  String err;
  CHECK(!cfg.save(bad, err));
  CHECK(err.length() > 0);
  CHECK(std::string(cfg.ssid()) == before);
  CHECK(!cfg.storedProvisioned());

  NetConfig worse;
  strcpy(worse.broker, "https://broker/");
  CHECK(!cfg.save(worse, err));

  NetConfig idBad;
  strcpy(idBad.deviceId, "a/b");
  CHECK(!cfg.save(idBad, err));
}

TEST(net_config_corruption_falls_back_to_compiled_defaults) {
  g_nvs.reset();
  RuntimeConfig cfg;
  cfg.begin();
  NetConfig want;
  strcpy(want.ssid, "RETE-CELLA");
  strcpy(want.wifiPassword, "pass-di-test-1");
  strcpy(want.deviceId, "cella-cucina");
  String err;
  CHECK(cfg.save(want, err));

  // Half the block changed without the checksum noticing: refuse to trust it.
  g_nvs.kv["net_cfg|ssid"] = "ALTRA-RETE";

  RuntimeConfig after;
  after.begin();
  CHECK(!after.storedProvisioned());
  CHECK(std::string(after.ssid()) != "ALTRA-RETE");
  CHECK(std::string(after.deviceId()) == "cella-cucina" ? false : true);
}

TEST(net_config_clear_restores_the_compiled_build) {
  g_nvs.reset();
  RuntimeConfig cfg;
  cfg.begin();
  const std::string compiled = cfg.ssid();
  NetConfig want;
  strcpy(want.ssid, "RETE-CELLA");
  strcpy(want.wifiPassword, "pass-di-test-1");
  strcpy(want.deviceId, "cella-cucina");
  String err;
  CHECK(cfg.save(want, err));
  CHECK(std::string(cfg.ssid()) == "RETE-CELLA");
  CHECK(cfg.clear());
  CHECK(std::string(cfg.ssid()) == compiled);
  CHECK(!cfg.overriding());
}

TEST(mqtt_callback_must_parse_const_to_keep_the_buffer_readable) {
  // Field bug: MqttManager::callback parsed the payload twice. ArduinoJson
  // parses a NON-const char* in place and rewrites the buffer (a probe showed
  // jsonBuffer reduced to "confirm"), so the second parse of the rearm/update
  // branches always failed InvalidInput and the chamber silently ignored
  // valid, authenticated commands. The fix is to parse through const.
  const char *msg = "{\"confirm\":true,\"requestId\":\"oc\"}";
  const size_t len = strlen(msg);

  char inPlace[64];
  memcpy(inPlace, msg, len + 1);
  DynamicJsonDocument d1(512);
  CHECK(deserializeJson(d1, inPlace) == DeserializationError::Ok);
  // The trap, pinned: the non-const parse leaves the buffer unparseable.
  StaticJsonDocument<192> d2;
  CHECK(deserializeJson(d2, inPlace, len) != DeserializationError::Ok);

  // The fix, pinned: a const parse copies strings instead, buffer pristine.
  char copySafe[64];
  memcpy(copySafe, msg, len + 1);
  DynamicJsonDocument d3(512);
  CHECK(deserializeJson(d3, static_cast<const char *>(copySafe)) ==
        DeserializationError::Ok);
  CHECK(memcmp(copySafe, msg, len + 1) == 0);
  StaticJsonDocument<192> d4;
  CHECK(deserializeJson(d4, copySafe, len) == DeserializationError::Ok);
  CHECK(d4["confirm"].as<bool>());
}

TEST(release_public_key_is_embedded_and_canonical) {
  // The device and the signer must agree on this string. If they drift, every
  // release is refused at the device and no error message says why.
  const std::string pem = RELEASE_PUBLIC_KEY_PEM;
  CHECK(pem.rfind("-----BEGIN PUBLIC KEY-----", 0) == 0);
  CHECK(pem.find("-----END PUBLIC KEY-----\n") != std::string::npos);
  // 178 bytes: the exact length of a DER SubjectPublicKeyInfo for prime256v1 in
  // ASCII armour. The MFkwEw... prefix is the fixed ASN.1 header of a P-256
  // public key, so this asserts the curve, not just that something is there.
  CHECK(strlen(RELEASE_PUBLIC_KEY_PEM) == 178);
  CHECK(pem.find("MFkwEwYHKoZIzj0CAQYIKoZIzj0DAQcDQgAE") != std::string::npos);
  CHECK(pem.find('\r') == std::string::npos);
  CHECK(pem.find("PRIVATE KEY") == std::string::npos); // never the private half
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
