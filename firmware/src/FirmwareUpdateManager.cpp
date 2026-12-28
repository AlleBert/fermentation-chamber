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
  if ((s == UpdateState::DOWNLOADING || s == UpdateState::VERIFYING) && !_pumping) {
    _journal->transition(UpdateState::FAILED, _journal->releaseId(),
                         "reset during download");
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

  if (s != UpdateState::PENDING && s != UpdateState::DEFERRED)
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
        strcmp(_journal->requestId(), _lastAttemptedId) == 0) {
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
  (void)nowEpoch;
  char body[1600];
  size_t len = 0;

  // Reserve before the network: one TLS session per boot is all this board can
  // afford, and the writer's page buffer cannot be allocated after it. See
  // UpdateTransport::beginAttempt.
  if (!_transport->beginAttempt()) {
    _journal->transition(UpdateState::FAILED, _journal->releaseId(),
                         "cannot reserve the flash writer");
    return;
  }

  _journal->transition(UpdateState::DOWNLOADING, _journal->releaseId(),
                       "fetching manifest");
  markTlsSessionUsed();
  if (!_transport->fetchManifest(body, sizeof(body), len)) {
    _journal->transition(UpdateState::FAILED, _journal->releaseId(),
                         "manifest fetch failed");
    return;
  }

  ManifestStatus st = validateReleaseManifest(
      body, len, nowEpoch, netconf.deviceId(), UPDATE_CHIP_ID, FIRMWARE_VERSION,
      _manifest, _verifySignature, _verifyCtx);
  if (st != ManifestStatus::OK) {
    // Hand the reservation and the session back: nothing will be written in this
    // attempt, and an open esp_ota sequence with a page buffer held would
    // otherwise sit there until an unrelated retry, possibly hours later.
    _transport->abortImage();
    _journal->transition(UpdateState::FAILED, _journal->releaseId(),
                         manifestStatusText(st));
    return;
  }

  _haveManifest = true;
  _journal->transition(UpdateState::VERIFYING, _manifest.releaseId,
                       "manifest signed and addressed to this device");

  stepDownloading();
}

void FirmwareUpdateManager::stepVerifying() {}

void FirmwareUpdateManager::stepDownloading() {
  if (!_haveManifest)
    return;

  if (!_transport->openImage(_manifest)) {
    _journal->transition(UpdateState::FAILED, _manifest.releaseId,
                         "image URL refused by the host");
    return;
  }

  if (!_transport->beginImage(_manifest.size)) {
    _journal->transition(UpdateState::FAILED, _manifest.releaseId,
                         "cannot open the inactive slot");
    return;
  }

  _journal->transition(UpdateState::DOWNLOADING, _manifest.releaseId,
                       "streaming image");
  uint16_t emptyReads = 0;

  while (_transport->bytesWritten() < _manifest.size) {
    const int n = _transport->readChunk(_chunk, sizeof(_chunk));
    if (n < 0) {
      _transport->abortImage();
      _journal->transition(UpdateState::FAILED, _manifest.releaseId,
                           "download interrupted");
      return;
    }
    if (n == 0) {
      if (++emptyReads > kMaxEmptyReads) {
        _transport->abortImage();
        _journal->transition(UpdateState::FAILED, _manifest.releaseId,
                             "download stalled");
        return;
      }
      continue;
    }
    emptyReads = 0;
    if ((uint32_t)_transport->bytesWritten() + (uint32_t)n > _manifest.size) {
      // More bytes than the manifest promised: the peer is lying or the link is
      // corrupt. Never write past the declared length.
      _transport->abortImage();
      _journal->transition(UpdateState::FAILED, _manifest.releaseId,
                           "image longer than the manifest declared");
      return;
    }
    if (!_transport->writeChunk(_chunk, (size_t)n)) {
      _transport->abortImage();
      _journal->transition(UpdateState::FAILED, _manifest.releaseId,
                           "flash write failed");
      return;
    }
  }

  // The declared length is a promise, not a suggestion. Reading once past the
  // end costs nothing and catches a peer that is serving a different (or longer)
  // asset than the manifest describes - which is exactly the case where the
  // sha256 would still match the FIRST bytes.
  {
    const int extra = _transport->readChunk(_chunk, sizeof(_chunk));
    if (extra > 0) {
      _transport->abortImage();
      _journal->transition(UpdateState::FAILED, _manifest.releaseId,
                           "image longer than the manifest declared");
      return;
    }
  }

  if (!_transport->endImage()) {
    _transport->abortImage();
    _journal->transition(UpdateState::FAILED, _manifest.releaseId,
                         "slot write failed");
    return;
  }

  // The manifest's own field is the reference: it is covered by the signature, so
  // an attacker who changes it has to break ECDSA-P256 first. Comparing here, in
  // code the host suite drives, rather than inside the transport is the point -
  // "we check the hash" has been the wording since this file existed, and until
  // now nothing ever computed one over the downloaded bytes.
  char digest[65] = {0};
  if (!_transport->imageDigestHex(digest, sizeof(digest))) {
    _journal->transition(UpdateState::FAILED, _manifest.releaseId,
                         "image digest unavailable");
    return;
  }
  if (!digestsMatch(digest, _manifest.sha256Hex)) {
    // The slot holds bytes, otadata does NOT point at them: an unverified image is
    // inert, and it stays that way until a matching one arrives.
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
