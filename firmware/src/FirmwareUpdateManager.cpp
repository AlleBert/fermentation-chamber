#include "FirmwareUpdateManager.h"

#include "RuntimeConfig.h"

#include <cstring>

namespace {
// How long a device waits between download polls, and how many consecutive
// empty reads before the attempt is abandoned. Without a ceiling a dead link
// leaves the journal in DOWNLOADING forever while the chamber sits idle.
const unsigned long kPollIntervalMs = 1000;
const uint16_t kMaxEmptyReads = 120; // ~2 minutes of silence
} // namespace

bool FirmwareUpdateManager::checkAvailability(uint32_t nowEpoch) {
  markTlsSessionUsed();
  char body[1600];
  size_t len = 0;
  ReleaseManifest candidate;

  _availabilityKnown = true;
  if (!_transport || !_transport->fetchManifest(body, sizeof(body), len)) {
    strncpy(_availabilityReason, "manifest not reachable",
            sizeof(_availabilityReason) - 1);
    return false;
  }
  const ManifestStatus st = validateReleaseManifest(
      body, len, nowEpoch, netconf.deviceId(), UPDATE_CHIP_ID, FIRMWARE_VERSION,
      candidate, _verifySignature, _verifyCtx);
  if (st != ManifestStatus::OK) {
    strncpy(_availabilityReason, manifestStatusText(st),
            sizeof(_availabilityReason) - 1);
    _availableRelease[0] = '\0';
    _availableVersion[0] = '\0';
    return false;
  }
  strncpy(_availableRelease, candidate.releaseId, sizeof(_availableRelease) - 1);
  _availableRelease[sizeof(_availableRelease) - 1] = '\0';
  strncpy(_availableVersion, candidate.version, sizeof(_availableVersion) - 1);
  _availableVersion[sizeof(_availableVersion) - 1] = '\0';
  _availabilityReason[0] = '\0';
  return true;
}

void FirmwareUpdateManager::begin(UpdateJournal *journal, ControlLogic *control,
                                  SafetyManager *safety,
                                  UpdateTransport *transport,
                                  SignatureVerifier verify, void *verifyCtx) {
  _verifySignature = verify;
  _verifyCtx = verifyCtx;
  _journal = journal;
  _control = control;
  _safety = safety;
  _transport = transport;
  // Per-boot state, cleared here rather than left to the accident of RAM coming up
  // zeroed. begin() is called from setup(), so calling it again means "this is a new
  // boot": the TLS window is open again, no request has been attempted in it yet,
  // and no reboot has been requested. Tests drive multi-boot downloads through this.
  _tlsSessionSeen = false;
  _rebootForFetch = false;
  _retryScheduled = false;
  _rebootToApply = false;
  _pumping = false;
  _haveManifest = false;
  _lastAttemptedId[0] = '\0';
  _availableRelease[0] = '\0';
  _availableVersion[0] = '\0';
  _availabilityReason[0] = '\0';
  _lastAvailabilityMs = 0;
  _availabilityKnown = false;
  if (_journal)
    _journal->load();
}

bool FirmwareUpdateManager::request(const char *requestId,
                                    const char *releaseId, uint32_t nowEpoch,
                                    uint32_t ttlSeconds) {
  if (!_journal)
    return false;
  return _journal->acquireLease(requestId, releaseId, nowEpoch, ttlSeconds);
}

const char *FirmwareUpdateManager::deferralReason(uint32_t nowEpoch) const {
  if (!_journal || !_journal->leaseLive(nowEpoch))
    return "";
  if (_safety && _safety->isEmergencyShutdown())
    return "safety latch is set";
  if (_control && _control->isProgramActive())
    return "a program is running";
  // An autotune holds the heater open-loop: rebooting mid-tune would abandon it
  // and lose a 45 minute measurement.
  if (_control && _control->isAutotuneOverride())
    return "an autotune is running";
  return "";
}

bool FirmwareUpdateManager::digestsMatch(const char *computed, const char *expected) {
  // Exact length, case-insensitive nibbles, and no early return: a digest
  // comparison that stops at the first difference tells an attacker how far they
  // got, and one that uses strcmp silently fails on the uppercase hex some
  // tools emit. Both mistakes look like "it works" until they don't.
  if (computed == nullptr || expected == nullptr)
    return false;
  int diff = 0;
  size_t i = 0;
  for (; i < 64; ++i) {
    const char a = lowerNibble(computed[i]);
    const char b = lowerNibble(expected[i]);
    if (a == '\0' || b == '\0')
      return false;
    diff |= (a ^ b);
  }
  if (computed[i] != '\0' || expected[i] != '\0')
    return false;
  return diff == 0;
}

char FirmwareUpdateManager::lowerNibble(char c) {
  return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
}

void FirmwareUpdateManager::notifyTlsSessionStarted() { _tlsSessionSeen = true; }

// Called by every path that opens a TLS session of our own. The window is
// consumed by the first handshake of the boot whichever host it was for: after
// the availability poll the install fetch is no longer affordable, which is why
// a pending request deliberately skips the poll (PENDING is not quiescent).
void FirmwareUpdateManager::markTlsSessionUsed() { _tlsSessionSeen = true; }

void FirmwareUpdateManager::update(unsigned long nowMs, uint32_t nowEpoch) {
  if (!_journal || !_transport)
    return;

  // Nothing below may run on an unsynced clock. leaseLive(), the manifest
  // issuedAt/expiresAt validation and the "lease expired before download" branch all
  // compare an epoch, and epoch=10 answers every one of them with "expired" - so a
  // resumable download (live lease, cached signed manifest, committed bytes in the
  // slot) dies as "download not resumable", and a fresh request dies as CANCELLED,
  // neither of them true. Measured on the chamber 2027-01-02: loop() ticks ~1 s after
  // System Ready, SNTP lands ~10-20 s after association, and every boot whose state
  // was DOWNLOADING skipped the boot-window clock wait (it was written for
  // PENDING/DEFERRED) and ran straight into that false verdict.
  if (!UpdateJournal::clockIsValid(nowEpoch)) {
    static bool warned = false;
    if (!warned) {
      warned = true;
      DEBUG_PRINTLN("[UPD] clock not synced - no time decision until it is");
    }
    return;
  }

  // Outside the clean window no HTTPS is attempted at all: neither the
  // availability poll nor the install fetch. The failure mode is not "slow", it
  // is a BIGNUM allocation error that surfaces as a certificate problem, and a
  // request that dies that way looks like a broken release to whoever is
  // reading the dashboard.
  const bool windowClosed = _tlsSessionSeen;

  // Availability poll. Read-only: it fetches the manifest the device would
  // install and validates it, without touching a slot. Without this the
  // dashboard would have to guess whether an update exists.
  if (!windowClosed && s_isQuiescent(_journal->state()) &&
      (uint32_t)(nowMs - _lastAvailabilityMs) >= UPDATE_POLL_INTERVAL_MS) {
    _lastAvailabilityMs = nowMs;
    checkAvailability(nowEpoch);
  }

  const UpdateState s = _journal->state();

  // Applying a staged image. Without this branch the machine stopped at STAGED:
  // the download ran, the signature and digest verified, otadata was switched,
  // and the device kept booting the old firmware while the dashboard said "slot
  // written, reboot pending" forever. The reboot waits for a quiescent chamber -
  // an 8 hour program is not interrupted to apply a firmware update - but it is
  // NOT gated on the lease: the bytes are already verified and the slot already
  // selected, so expiring a timer must not strand them.
  // Reconcile the journal with reality. DOWNLOADING and VERIFYING describe a
  // transfer in flight, and after a reset there is no transfer: no socket, no
  // TLS session, no partial write that anyone will ever finish. Left alone, that
  // state owns the lease and every new request is refused for the whole TTL
  // (observed on the board when a flash landed mid-download: thirteen refusals in
  // a second, "state=3", and the update machine unreachable for 30 minutes).
  // Failing it here costs a retry and keeps the chamber's update path alive.
  // A download interrupted by a reboot is the normal case this machine is built
  // for, not an error - PROVIDED the state needed to continue survived: a live
  // lease (the operator still wants it) and the cached signed manifest (the bytes
  // to fetch and their digest). When both hold, DOWNLOADING means "resume from
  // journal.imageOffset()". When they do not, the state is an orphan left by a
  // reset (observed on the board: it owned the lease and refused every later
  // request for the full TTL), and failing it costs a retry.
  const bool resumable =
      s == UpdateState::DOWNLOADING && !_pumping &&
      _journal->leaseLive(nowEpoch) && _journal->hasCachedManifest();
  if ((s == UpdateState::DOWNLOADING && !_pumping && !resumable) ||
      (s == UpdateState::VERIFYING && !_pumping)) {
    _journal->transition(UpdateState::FAILED, _journal->releaseId(),
                         s == UpdateState::VERIFYING ? "reset during verify"
                                                   : "download not resumable");
    return;
  }

  if (s == UpdateState::STAGED) {
    if (applyBlocked())
      return;
    _journal->transition(UpdateState::REBOOTING, _journal->releaseId(),
                         "rebooting into the staged slot");
    _rebootToApply = true;
    return;
  }

  if (s != UpdateState::PENDING && s != UpdateState::DEFERRED && !resumable)
    return;

  if (!_journal->leaseLive(nowEpoch)) {
    // Expired before it could run: release without installing.
    _journal->transition(UpdateState::CANCELLED, _journal->releaseId(),
                         "lease expired before download");
    _journal->releaseLease();
    return;
  }

  const char *blocked = deferralReason(nowEpoch);
  if (blocked[0] != '\0') {
    _journal->transition(UpdateState::DEFERRED, _journal->releaseId(), blocked);
    return; // keep the lease; retry on the next poll
  }

  if (windowClosed && resumable) {
    // Partial bytes are already in the slot and the manifest is cached, so the
    // only thing missing is another clean TLS window. Bounded by the journal's
    // stall count (a chunk that commits nothing) rather than by the request id,
    // because finishing legitimately takes several boots.
    _rebootForFetch = true;
    return;
  }

  if (windowClosed) {
    // Keep the lease, ask for a reboot, and let the boot-time fetch do the
    // work. Cancelled would be a lie: the operator asked for this release.
    // Per REQUEST, not per boot. Rebooting for a request that already failed in
    // this boot would loop the chamber on a bad release, which a reboot cannot
    // fix. But refusing every later request for the rest of the boot was the bug:
    // a download killed by a transient beacon loss left the new request parked as
    // DEFERRED with a live lease, and the operator could not retry for the whole
    // TTL. A different requestId is a new decision and gets a new reboot.
    if (_lastAttemptedId[0] != '\0' &&
        strcmp(_journal->requestId(), _lastAttemptedId) == 0 && !_retryScheduled) {
      _rebootForFetch = false;
      _journal->transition(UpdateState::DEFERRED, _journal->releaseId(),
                           "already attempted this boot (new request to retry)");
      return;
    }
    _rebootForFetch = true;
    _journal->transition(UpdateState::DEFERRED, _journal->releaseId(),
                         "awaiting a clean TLS window (reboot)");
    return;
  }

  if (s == UpdateState::DEFERRED)
    _journal->transition(UpdateState::PENDING, _journal->releaseId(),
                         "conditions clear");

  if (const char *rid = _journal->requestId())
    strncpy(_lastAttemptedId, rid, sizeof(_lastAttemptedId) - 1);
  _lastAttemptedId[sizeof(_lastAttemptedId) - 1] = '\0';
  _pumping = true;
  stepPending(nowEpoch);
  _pumping = false;
}

void FirmwareUpdateManager::stepPending(uint32_t nowEpoch) {
  char body[UpdateJournal::kManifestLen];
  size_t len = 0;

  // Resuming boot: the manifest is already in NVS and already passed signature
  // validation. Re-fetching it would burn the only TLS handshake this boot can
  // afford before a single image byte moved, so the cached text is reused - and
  // re-validated below anyway, because expiry is a function of the clock, not of
  // when it was first seen.
  if (resumableSession()) {
    snprintf(body, sizeof(body), "%s", _journal->cachedManifest());
    len = strlen(body);
  }

  // Reserve before the network: one TLS session per boot is all this board affords
  // and the flash writer must not have to win an allocation afterwards.
  if (!_transport->beginAttempt()) {
    _journal->transition(UpdateState::FAILED, _journal->releaseId(),
                         "cannot reserve the flash writer");
    return;
  }

  if (!resumableSession()) {
    _journal->transition(UpdateState::DOWNLOADING, _journal->releaseId(),
                         "fetching manifest");
    markTlsSessionUsed();
    if (!_transport->fetchManifest(body, sizeof(body), len)) {
      _transport->abortImage();
      // Back to PENDING, not FAILED: without a cached manifest a DOWNLOADING journal
      // is by definition "not resumable" and the next boot would wipe the request
      // anyway. PENDING with a live lease refetches at the next clean window, and
      // the shared stall budget bounds how many boots that may take.
      _journal->transition(UpdateState::PENDING, _journal->releaseId(),
                           "manifest fetch failed - retrying");
      retryNextBoot("manifest fetch failed");
      return;
    }
  }

  ManifestStatus st = validateReleaseManifest(
      body, len, nowEpoch, netconf.deviceId(), UPDATE_CHIP_ID, FIRMWARE_VERSION,
      _manifest, _verifySignature, _verifyCtx);
  if (st != ManifestStatus::OK) {
    _transport->abortImage();
    _journal->transition(UpdateState::FAILED, _journal->releaseId(),
                         manifestStatusText(st));
    return;
  }

  // Cache only after the signature check: an unsigned document must never become
  // the thing later boots trust.
  if (!_journal->hasCachedManifest() &&
      !_journal->cacheManifest(body, len)) {
    _transport->abortImage();
    _journal->transition(UpdateState::FAILED, _journal->releaseId(),
                         "manifest not storable");
    return;
  }

  _haveManifest = true;
  runDownloadSession(nowEpoch);
}

void FirmwareUpdateManager::retryNextBoot(const char *reason) {
  const uint8_t stalls = _journal->bumpResumeStall();
  if (stalls >= UPDATE_MAX_RESUME_STALLS) {
    _journal->transition(UpdateState::FAILED, _journal->releaseId(), reason);
    return;
  }
  DEBUG_PRINTF("[UPD] %s (%u stalls) - rebooting to retry\n", reason,
               (unsigned)stalls);
  _rebootForFetch = true;
  _retryScheduled = true;
}

bool FirmwareUpdateManager::resumableSession() const {
  // Only the cached manifest is checked here. The caller (update()) has already
  // established that the lease is live for its own epoch - re-deriving the clock
  // here would compare a different instant, and time(nullptr) in a device-pull
  // state machine should appear exactly once per tick.
  return _journal != nullptr && _journal->hasCachedManifest();
}

// One TLS session, one chunk. The chunk size is a budget, not a hope: when it is
// spent the transport is closed on purpose and the remaining bytes wait for the
// next boot, which turns "the radio died at 12 s" from a failed update into one
// more round trip.
void FirmwareUpdateManager::runDownloadSession(uint32_t nowEpoch) {
  (void)nowEpoch;
  const uint32_t size = _manifest.size;
  uint32_t start = _journal->imageOffset();
  if (start > size) {
    // Progress that exceeds the declared length cannot be reconciled with this
    // release; start over rather than hash a Frankenstein slot.
    start = 0;
    _journal->setImageOffset(0);
  }
  uint32_t budget = UPDATE_CHUNK_BYTES;
  if (budget == 0 || start + budget > size)
    budget = size - start;
  const uint32_t target = start + budget;

  _journal->transition(UpdateState::DOWNLOADING, _manifest.releaseId,
                       start == 0 ? "streaming image" : "resuming image");

  markTlsSessionUsed();
  if (!_transport->openImage(_manifest, start)) {
    _transport->abortImage();
    const int status = _transport->openStatus();
    if (status >= 400 || (status == 200 && start > 0)) {
      // The host ANSWERED. A 404 asset or a Range-ignoring 200 will be the same
      // answer next boot, so this is the failure the budget exists to stop early.
      char why[48];
      if (status == 200)
        snprintf(why, sizeof(why), "host ignored Range");
      else
        snprintf(why, sizeof(why), "image refused (HTTP %d)", status);
      _journal->transition(UpdateState::FAILED, _journal->releaseId(), why);
      return;
    }
    // No answer at all - usually the radio. The offset and the cached manifest
    // survive; retry from the same place at the next boot.
    retryNextBoot("image request refused");
    return;
  }
  if (!_transport->beginImage(size)) {
    _transport->abortImage();
    _journal->transition(UpdateState::FAILED, _manifest.releaseId,
                         "cannot open the inactive slot");
    return;
  }

  uint16_t emptyReads = 0;
  uint32_t lastPersisted = _transport->committedOffset();

  // Loop on ACCEPTED bytes, not committed ones. committedOffset is sector aligned,
  // so the last partial sector of an image is never committed - endImage() flushes it
  // after the loop. Comparing against committed here made the final boot fetch
  // nothing, look stalled, and abandon a download that was already complete.
  while (_transport->bytesWritten() < target) {
    const int n = _transport->readChunk(_chunk, sizeof(_chunk));
    if (n < 0)
      break; // link died: whatever is committed is still good
    if (n == 0) {
      if (++emptyReads > kMaxEmptyReads)
        break;
      continue;
    }
    emptyReads = 0;
    if (!_transport->writeChunk(_chunk, (size_t)n)) {
      _transport->abortImage();
      // Ask the transport which wall it hit: "flash write failed" for a peer that
      // served more than the Range asked for would send an operator to the wrong
      // machine entirely.
      _journal->transition(
          UpdateState::FAILED, _manifest.releaseId,
          _transport->overLength() ? "image longer than the manifest declared"
                                   : "flash write failed");
      return;
    }
    // Persist at sector-group granularity, not per sector: 1.3 MB is 317 sectors,
    // and the namespace is 16 KB shared with the network block. Losing a few
    // sectors to a reset only costs a re-fetch.
    const uint32_t committed = _transport->committedOffset();
    if (committed >= lastPersisted + 65536 || committed >= target) {
      _journal->setImageOffset(committed);
      lastPersisted = committed;
    }
  }

  const uint32_t accepted = _transport->bytesWritten();
  const uint32_t committed = _transport->committedOffset();
  // Over-length guard: the peer served more than the manifest promised, so what is
  // in the slot is not the release that was signed.
  if (accepted > size) {
    _transport->abortImage();
    _journal->transition(UpdateState::FAILED, _manifest.releaseId,
                         "image longer than the manifest declared");
    return;
  }

  if (accepted < size) {
    // Chunk spent or link lost. Keep DOWNLOADING and the offset; the next boot
    // continues. Only a boot that committed NOTHING counts as a stall, so a slow
    // but advancing download never trips the limit.
    _transport->closeStream();
    _journal->setImageOffset(committed);
    if (committed <= start) {
      const uint8_t stalls = _journal->bumpResumeStall();
      if (stalls >= UPDATE_MAX_RESUME_STALLS) {
        _journal->transition(UpdateState::FAILED, _manifest.releaseId,
                             "download made no progress");
        return;
      }
      DEBUG_PRINTF("[UPD] chunk committed nothing (%u stalls)\n",
                   (unsigned)stalls);
    } else {
      _journal->resetResumeStalls();
      DEBUG_PRINTF("[UPD] chunk committed %lu/%lu\n", (unsigned long)committed,
                   (unsigned long)size);
    }
    _rebootForFetch = true;
    return;
  }

  // Complete: verify what is ACTUALLY in flash, then make it bootable.
  if (!_transport->endImage()) {
    _transport->abortImage();
    _journal->transition(UpdateState::FAILED, _manifest.releaseId,
                         "slot read-back failed");
    return;
  }
  char digest[65] = {0};
  if (!_transport->imageDigestHex(digest, sizeof(digest))) {
    _journal->transition(UpdateState::FAILED, _manifest.releaseId,
                         "image digest unavailable");
    return;
  }
  if (!digestsMatch(digest, _manifest.sha256Hex)) {
    _journal->transition(UpdateState::FAILED, _manifest.releaseId,
                         "image sha256 mismatch");
    return;
  }
  if (!_transport->markBootable()) {
    _journal->transition(UpdateState::FAILED, _manifest.releaseId,
                         "boot partition not switched");
    return;
  }
  _journal->transition(UpdateState::STAGED, _manifest.releaseId,
                       "slot written, reboot pending");
}
// Whether a staged image may be booted into right now. Unlike a fresh request this
// is NOT gated on the lease: the bytes are verified and the slot already selected,
// so letting a timer expire must not strand a finished update. It is gated on the
// chamber being idle, because a firmware reboot in the middle of an 8 hour program
// would end the fermentation the program exists to run.
bool FirmwareUpdateManager::applyBlocked() const {
  if (!_journal)
    return true;
  if (_safety && _safety->isEmergencyShutdown())
    return true;
  if (_control && _control->isProgramActive())
    return true;
  if (_control && _control->isAutotuneOverride())
    return true;
  return false;
}

bool FirmwareUpdateManager::selfTest() {
  if (!_control || !_safety)
    return false;
  // A latch after the reboot means the new image already did something wrong,
  // or the chamber is genuinely unsafe; either way it is not a confirmed boot.
  if (_safety->isEmergencyShutdown())
    return false;
  return true;
}

bool FirmwareUpdateManager::resumeAfterReboot() {
  if (!_journal)
    return false;
  if (_journal->state() != UpdateState::CONFIRMING)
    return false;

  // One boot charged against this image before anything is trusted.
  const bool budgetLeft = _journal->noteBootAttempt();

  if (selfTest() && budgetLeft) {
    _journal->markBootConfirmed();
    return true;
  }

  _journal->transition(
      UpdateState::ROLLED_BACK, _journal->releaseId(),
      budgetLeft ? "self-test failed" : "boot attempts exhausted");
  return false; // caller performs the rollback and reboot
}
