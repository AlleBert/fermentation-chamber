// Window-latched temporal PWM for a bang-bang actuator.
//
// HumidityControl grew this inline, and the inline version had two bugs the
// extraction is meant to make impossible: a duty written mid-window took effect
// immediately (so the delivered fraction could never be predicted), and the
// minimum-ON pulse was applied without recording what had actually been
// delivered, so a 1 % request could silently become 5 % with no one the wiser.
//
// Contract:
//   - the duty is latched at the window edge; setDuty() mid-window changes the
//     NEXT window only;
//   - 0 % never turns the actuator on, 100 % never turns it off;
//   - a nonzero duty that would produce a pulse shorter than minOnMs is
//     delivered as one minOnMs pulse, because a shorter pulse does nothing on
//     this hardware. realizedDuty() reports the truth so the caller can see the
//     over-delivery instead of being told the request was met.
//   - OFF is held for at least minOffMs, so a window cannot produce two edges
//     closer together than the actuator's own cycle limit.
//
// All timing uses unsigned deltas and an explicit nowMs, so it is testable with
// a fake clock and survives the ~49.7-day millis() wrap.

#ifndef TEMPORAL_PWM_H
#define TEMPORAL_PWM_H

#include <cstdint>

class TemporalPwm {
public:
  void begin(unsigned long windowMs, unsigned long minOnMs,
             unsigned long minOffMs);

  // Requested duty cycle, 0..100 percent. Takes effect at the next window.
  void setDuty(float percent);

  // Advances the stage. Returns the actuator state for this tick.
  bool update(unsigned long nowMs);

  float duty() const { return latchedDuty_; }
  float requestedDuty() const { return requestedDuty_; }

  // Fraction actually delivered in the most recently completed window.
  float realizedDuty() const { return realizedDuty_; }

  // True while the actuator is in its forced-OFF interphase.
  bool isOn() const { return on_; }

  void reset();

private:
  void closeWindow(unsigned long nowMs);
  // Latch the requested duty and recompute the ON phase for a new window.
  void startWindow(unsigned long nowMs);

  unsigned long windowMs_ = 10000;
  unsigned long minOnMs_ = 500;
  unsigned long minOffMs_ = 500;

  float requestedDuty_ = 0.0f;
  float latchedDuty_ = 0.0f;
  float realizedDuty_ = 0.0f;

  unsigned long windowStart_ = 0;
  unsigned long onLengthMs_ = 0;
  unsigned long onSinceMs_ = 0;
  unsigned long deliveredOnMs_ = 0;
  unsigned long offSinceMs_ = 0;
  bool on_ = false;
  // One ON phase per window. Without this the stage re-armed itself as
  // soon as minOff elapsed and delivered several pulses, i.e. far more than the
  // duty that was latched.
  bool pulseDone_ = false;
  bool started_ = false;
};

#endif // TEMPORAL_PWM_H
