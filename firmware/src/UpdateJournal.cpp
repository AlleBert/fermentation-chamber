#include "UpdateJournal.h"

#include <Preferences.h>
#include <cstring>

const char *updateStateText(UpdateState s) {
  switch (s) {
  case UpdateState::IDLE:
    return "idle";
  case UpdateState::PENDING:
    return "pending";
  case UpdateState::DEFERRED:
    return "deferred";
  case UpdateState::DOWNLOADING:
    return "downloading";
  case UpdateState::VERIFYING:
    return "verifying";
  case UpdateState::STAGED:
    return "staged";
  case UpdateState::REBOOTING:
    return "rebooting";
  case UpdateState::CONFIRMING:
    return "confirming";
  case UpdateState::SUCCEEDED:
    return "succeeded";
  case UpdateState::FAILED:
    return "failed";
  case UpdateState::CANCELLED:
    return "cancelled";
  case UpdateState::ROLLED_BACK:
    return "rolled-back";
  }
  return "unknown";
}

namespace {
const char *const NS = "upd";
// A new image gets this many boots to prove itself before the journal insists on
// a rollback. Two is the minimum that distinguishes "the first boot after a write
// crashed" from "the image never comes up".
const uint8_t kMaxBootAttempts = 3;

void copyInto(char *dst, size_t cap, const char *src) {
  if (!src) {
    dst[0] = '\0';
    return;
  }
  strncpy(dst, src, cap - 1);
  dst[cap - 1] = '\0';
}
} // namespace

bool UpdateJournal::load() {
  Preferences prefs;
  if (!prefs.begin(NS, true)) {
    // No namespace is not an error: it means this device has never been asked to
    // update. Stay IDLE and let the first request create it.
    _state = UpdateState::IDLE;
    _releaseId[0] = '\0';
    _requestId[0] = '\0';
    _reason[0] = '\0';
    _bootAttempts = 0;
    _leaseExpiresAt = 0;
    return false;
  }

  _state = static_cast<UpdateState>(prefs.getUChar("state", 0));
  copyInto(_releaseId, sizeof(_releaseId),
           prefs.getString("relid", "").c_str());
  copyInto(_requestId, sizeof(_requestId),
           prefs.getString("reqid", "").c_str());
  copyInto(_reason, sizeof(_reason), prefs.getString("reason", "").c_str());
  _bootAttempts = (uint8_t)prefs.getUInt("boots", 0);
  _leaseExpiresAt = prefs.getUInt("lease", 0);
  prefs.end();

  // Counted past the ceiling on purpose: load() must not turn "no attempts
  // left" back into "one more try" by clamping.
  (void)0;
  return true;
}

bool UpdateJournal::save() {
  Preferences prefs;
  if (!prefs.begin(NS, false))
    return false;
  prefs.putUChar("state", (uint8_t)_state);
  prefs.putString("relid", _releaseId);
  prefs.putString("reqid", _requestId);
  prefs.putString("reason", _reason);
  prefs.putUInt("boots", _bootAttempts);
  prefs.putUInt("lease", _leaseExpiresAt);
  prefs.end();
  return true;
}

bool UpdateJournal::transition(UpdateState to, const char *releaseId,
                               const char *reason) {
  const bool stateChanged = (to != _state);
  const bool relChanged =
      releaseId && strcmp(releaseId, _releaseId) != 0;

  // A new image resets its own boot budget; the same image keeps counting.
  if (relChanged)
    _bootAttempts = 0;

  if (releaseId)
    copyInto(_releaseId, sizeof(_releaseId), releaseId);
  copyInto(_reason, sizeof(_reason), reason ? reason : "");

  // Recording a reason on an unchanged state is still worth a write (the cause of
  // a failure may arrive later), but a bare repeat of the same state is not.
  if (!stateChanged && !relChanged && !reason)
    return true;

  _state = to;
  if (to == UpdateState::FAILED)
    // A dead attempt must not hold the chamber out of a retry for the whole
    // lease TTL: the operator fixes the network/manifest and asks again
    // immediately. Replays of the failed request still die on the lease-less
    // fresh state (a new request needs a new id+release anyway), and the real
    // anti-install guard was never the lease — it is the signature, the size,
    // the digest and version monotonicity.
    releaseLease();
  return save();
}

bool UpdateJournal::noteBootAttempt() {
  // True while this image still has boots left in its budget. The call that
  // consumes the last one returns true; the next says roll back.
  if (_bootAttempts < 255)
    _bootAttempts++;
  save();
  return _bootAttempts <= kMaxBootAttempts;
}

bool UpdateJournal::markBootConfirmed() {
  _state = UpdateState::SUCCEEDED;
  _bootAttempts = 0;
  _leaseExpiresAt = 0;
  copyInto(_requestId, sizeof(_requestId), "");
  copyInto(_reason, sizeof(_reason), "boot confirmed");
  return save();
}

bool UpdateJournal::acquireLease(const char *requestId, const char *releaseId,
                                 uint32_t nowEpoch, uint32_t ttlSeconds) {
  if (!clockIsValid(nowEpoch))
    // A lease we cannot time cannot be honoured. Refusing here is the honest
    // answer: accepting it would ack accepted:true and then cancel the operator's
    // update on the next boot, when the real clock arrives and the lease turns
    // out to have expired 57 years ago.
    return false;

  if (_leaseExpiresAt > 0 && _leaseExpiresAt > nowEpoch &&
      strcmp(requestId ? requestId : "", _requestId) != 0)
    return false; // someone else's request is still live

  copyInto(_requestId, sizeof(_requestId), requestId);
  copyInto(_releaseId, sizeof(_releaseId), releaseId);
  _leaseExpiresAt = nowEpoch + ttlSeconds;
  _state = UpdateState::PENDING;
  return save();
}

void UpdateJournal::releaseLease() {
  _leaseExpiresAt = 0;
  copyInto(_requestId, sizeof(_requestId), "");
}

bool UpdateJournal::leaseLive(uint32_t nowEpoch) const {
  return _leaseExpiresAt > 0 && nowEpoch < _leaseExpiresAt;
}

void UpdateJournal::reset() {
  _state = UpdateState::IDLE;
  copyInto(_reason, sizeof(_reason), "");
  releaseLease();
  save();
}
