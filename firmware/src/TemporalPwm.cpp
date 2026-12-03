#include "TemporalPwm.h"

void TemporalPwm::begin(unsigned long windowMs, unsigned long minOnMs,
                        unsigned long minOffMs) {
  windowMs_ = windowMs ? windowMs : 10000;
  minOnMs_ = minOnMs;
  minOffMs_ = minOffMs;
  reset();
}

void TemporalPwm::reset() {
  requestedDuty_ = 0.0f;
  latchedDuty_ = 0.0f;
  realizedDuty_ = 0.0f;
  windowStart_ = 0;
  onLengthMs_ = 0;
  onSinceMs_ = 0;
  deliveredOnMs_ = 0;
  offSinceMs_ = 0;
  on_ = false;
  started_ = false;
}

void TemporalPwm::setDuty(float percent) {
  if (percent < 0.0f)
    percent = 0.0f;
  if (percent > 100.0f)
    percent = 100.0f;
  // Latched at the window edge by update(); writing it here would let a duty
  // change take effect mid-window and make the delivered fraction unpredictable.
  requestedDuty_ = percent;
}

void TemporalPwm::closeWindow(unsigned long nowMs) {
  if (windowMs_)
    realizedDuty_ = (float)deliveredOnMs_ * 100.0f / (float)windowMs_;
}

void TemporalPwm::startWindow(unsigned long nowMs) {
  windowStart_ = nowMs;
  latchedDuty_ = requestedDuty_;
  // Round once, then clamp up to the shortest pulse the hardware can make: a
  // 100 ms drive pulse on this piezo atomizes nothing, so delivering one 500 ms
  // pulse and reporting 5 % realized is more honest than delivering 100 ms and
  // reporting 1 %.
  unsigned long wanted =
      (unsigned long)((latchedDuty_ * (float)windowMs_) / 100.0f + 0.5f);
  if (latchedDuty_ <= 0.0f)
    onLengthMs_ = 0;
  else if (latchedDuty_ >= 100.0f)
    onLengthMs_ = windowMs_;
  else if (wanted < minOnMs_)
    onLengthMs_ = minOnMs_;
  else
    onLengthMs_ = wanted > windowMs_ ? windowMs_ : wanted;
  deliveredOnMs_ = 0;
  on_ = false;
  pulseDone_ = false;
  offSinceMs_ = nowMs;
}

bool TemporalPwm::update(unsigned long nowMs) {
  if (!started_) {
    started_ = true;
    startWindow(nowMs);
  }

  if ((uint32_t)(nowMs - windowStart_) >= (uint32_t)windowMs_) {
    // Window complete: publish what was delivered, latch the next duty and
    // restart. Nothing here depends on where in the previous window a setDuty()
    // happened.
    closeWindow(nowMs);
    startWindow(nowMs);
  }

  if (onLengthMs_ == 0 || pulseDone_) {
    on_ = false;
    offSinceMs_ = nowMs;
    return false;
  }

  if (!on_) {
    // Respect the minimum OFF interval before the next rising edge. With a
    // window shorter than minOn + minOff the ON phase simply starts when the
    // OFF floor is met, so the stage cannot deadlock itself OFF.
    if ((uint32_t)(nowMs - offSinceMs_) >= (uint32_t)minOffMs_ ||
        (uint32_t)(nowMs - windowStart_) >=
            (uint32_t)(windowMs_ - onLengthMs_)) {
      on_ = true;
      onSinceMs_ = nowMs;
    }
  } else {
    deliveredOnMs_ = (uint32_t)(nowMs - onSinceMs_);
    if (deliveredOnMs_ >= onLengthMs_) {
      on_ = false;
      pulseDone_ = true;
      offSinceMs_ = nowMs;
      deliveredOnMs_ = onLengthMs_;
    }
  }

  return on_;
}
