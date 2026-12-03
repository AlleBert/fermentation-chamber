// A physical button held for N milliseconds, with a cooldown.
//
// The chamber's emergency latch can only be cleared at the device (that is the
// point of a latch), so the panel needs a gesture that cannot happen by
// accident: press and hold the master button. This is the decision logic for
// that gesture, kept free of any display dependency so tests/host can drive it
// with a fake clock.
//
// Contract:
//   - fires exactly once per hold, after `holdMs` of CONTINUOUS pressure;
//   - releasing clears the hold, so a second fire needs a new press;
//   - while the press is held, a blocked fire is retried every call, so it
//     happens the instant the cooldown expires;
//   - `cooldownMs` is measured from the previous fire, which also rate-limits
//     `safety.resetEmergency()` for the caller.
//
// All comparisons use unsigned deltas, so they stay correct through the
// ~49.7-day millis() wrap.

#ifndef LONG_PRESS_RESET_H
#define LONG_PRESS_RESET_H

#include <cstdint>

class LongPressReset {
public:
  LongPressReset(uint32_t holdMs, uint32_t cooldownMs)
      : holdMs_(holdMs), cooldownMs_(cooldownMs) {}

  // Returns true on the call that completes the gesture.
  bool update(bool pressed, uint32_t nowMs) {
    if (!pressed) {
      holding_ = false;
      fired_ = false;
      return false;
    }

    if (!holding_) {
      holding_ = true;
      fired_ = false;
      holdStartMs_ = nowMs;
    }

    if (fired_)
      return false;
    if (elapsed(nowMs, holdStartMs_) < holdMs_)
      return false;
    if (hasFired_ && elapsed(nowMs, lastFireMs_) < cooldownMs_)
      return false;

    fired_ = true;
    hasFired_ = true;
    lastFireMs_ = nowMs;
    return true;
  }

  // Forget that anything ever happened (a fresh boot, or a reset performed by
  // another path such as the REST API).
  void reset() {
    holding_ = false;
    fired_ = false;
    hasFired_ = false;
    lastFireMs_ = 0;
    holdStartMs_ = 0;
  }

  bool cooldownActive(uint32_t nowMs) const {
    return hasFired_ && elapsed(nowMs, lastFireMs_) < cooldownMs_;
  }

private:
  static uint32_t elapsed(uint32_t now, uint32_t since) {
    return (uint32_t)(now - since);
  }

  uint32_t holdMs_;
  uint32_t cooldownMs_;
  bool holding_ = false;
  bool fired_ = false;
  bool hasFired_ = false;
  uint32_t lastFireMs_ = 0;
  uint32_t holdStartMs_ = 0;
};

#endif // LONG_PRESS_RESET_H
