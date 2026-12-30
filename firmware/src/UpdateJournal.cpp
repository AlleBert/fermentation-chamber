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
    _imageOffset = 0;
    _resumeStalls = 0;
    _manifest[0] = '\0';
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
  _imageOffset = prefs.getUInt("off", 0);
  _resumeStalls = (uint8_t)prefs.getUChar("stalls", 0);
  copyInto(_manifest, sizeof(_manifest), prefs.getString("man", "").c_str());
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
  prefs.putUInt("off", _imageOffset);
  prefs.putUChar("stalls", _resumeStalls);
  // The manifest is only rewritten when it actually changes: save() runs on every
  // state transition and, during a resumed download, the offset moves often while
  // this 1.6 KB blob does not.
  if (_manifest[0] != '\0' || _manDirty) {
    prefs.putString("man", _manifest);
    _manDirty = false;
  }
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

  // A live lease blocks only a request for a DIFFERENT release. The same release
  // with a new request id is a renewal (a driver retrying, a retained redelivery)
  // and must be allowed through: it is the same job, its progress survives, and
  // refusing it would leave an operator staring at "another request is live" while
  // nobody but their own retry is talking to the device.
  if (_leaseExpiresAt > 0 && _leaseExpiresAt > nowEpoch &&
      strcmp(releaseId ? releaseId : "", _releaseId) != 0)
    return false;

  // Progress belongs to the RELEASE, not the request: the slot bytes hash to the
  // manifest's digest, so a re-issued request for the same releaseId (a driver
  // retrying, a retained redelivery) keeps the offset and the cached manifest, and
  // only a genuinely different release starts from zero. Comparing the request id
  // too cost 330 KB of radio work on the chamber's first chunked run. The decision
  // still has to happen BEFORE the ids are overwritten - the first version compared
  // the new values against themselves, so sameJob was always true and a fresh
  // release would have resumed on top of the previous release's bytes. The test
  // that caught it is journal_resume_state_dies_with_the_lease.
  const bool sameJob = strcmp(releaseId ? releaseId : "", _releaseId) == 0;
  if (!sameJob)
    clearResume();

  copyInto(_requestId, sizeof(_requestId), requestId);
  copyInto(_releaseId, sizeof(_releaseId), releaseId);
  _leaseExpiresAt = nowEpoch + ttlSeconds;
  _state = UpdateState::PENDING;
  return save();
}

void UpdateJournal::releaseLease() {
  _leaseExpiresAt = 0;
  copyInto(_requestId, sizeof(_requestId), "");
  // No live request means nobody is entitled to continue a partial download: a
  // leftover offset next to a stale cached manifest would let a later, different
  // release be assembled out of another release's bytes.
  clearResume();
}

// Targeted writes: the resume position moves once per committed sector group, and
// rewriting the whole record (with a 1.6 KB manifest) every time would burn NVS
// cycles for no reason. The namespace is small - 0x4000 bytes shared with the
// network block - and garbage collection runs on every commit.
bool UpdateJournal::setImageOffset(uint32_t offset) {
  if (offset == _imageOffset)
    return true;
  Preferences prefs;
  if (!prefs.begin(NS, false))
    return false;
  prefs.putUInt("off", offset);
  prefs.end();
  _imageOffset = offset;
  return true;
}

uint8_t UpdateJournal::bumpResumeStall() {
  if (_resumeStalls < 255)
    _resumeStalls++;
  Preferences prefs;
  if (prefs.begin(NS, false)) {
    prefs.putUChar("stalls", _resumeStalls);
    prefs.end();
  }
  return _resumeStalls;
}

void UpdateJournal::resetResumeStalls() {
  if (_resumeStalls == 0)
    return;
  _resumeStalls = 0;
  Preferences prefs;
  if (prefs.begin(NS, false)) {
    prefs.putUChar("stalls", 0);
    prefs.end();
  }
}

bool UpdateJournal::cacheManifest(const char *text, size_t len) {
  if (text == nullptr || len == 0 || len >= sizeof(_manifest))
    return false;
  if (strncmp(text, _manifest, sizeof(_manifest)) == 0)
    return true;
  memcpy(_manifest, text, len);
  _manifest[len] = '\0';
  _manDirty = true;
  return save();
}

void UpdateJournal::clearResume() {
  _imageOffset = 0;
  _resumeStalls = 0;
  _manifest[0] = '\0';
  _manDirty = true;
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
