// Durable journal of update attempts.
//
// A device that reboots in the middle of an update has to answer three questions
// with no memory except flash: what was I doing, was this image ever proven to
// boot, and who asked for it. This struct is the answer, and it is the only
// reason a failed update ends on the previous image instead of on a bricked one.
//
// NVS namespace `upd`, one key per field, written only on a state change: this is
// a record, not telemetry, and flash writes are the expensive part.
//
// The lease
// ---------
// A remote request carries an id and an expiry. While a lease is live, a second
// request with a different id is refused. That is what stops an operator clicking
// "update" at 22:00, the device being offline, and the image installing itself at
// 04:00 because the command was still queued. An expired lease releases itself on
// the next poll without installing anything.

#ifndef UPDATE_JOURNAL_H
#define UPDATE_JOURNAL_H

#include <Arduino.h>
#include <cstdint>

enum class UpdateState : uint8_t {
  IDLE = 0,
  PENDING,
  DEFERRED,
  DOWNLOADING,
  VERIFYING,
  STAGED,
  REBOOTING,
  CONFIRMING,
  SUCCEEDED,
  FAILED,
  CANCELLED,
  ROLLED_BACK,
};

class UpdateJournal {
public:
  static const size_t kIdLen = 32;
  static const size_t kReasonLen = 64;
  // A signed manifest is a few hundred bytes; 1600 is the buffer the update
  // machine already uses to read one, so a whole manifest always fits.
  static const size_t kManifestLen = 1600;

  // The lowest epoch this device is allowed to treat as "I have a clock".
  // 1700000000 = 2023-11-14, the day before this project's first release: an
  // ESP32 that never reached SNTP reports seconds since boot (13, 42, ...), not
  // zero, so `epoch == 0` is not a usable test - and a lease timed against that
  // number expires the instant the real time arrives, which is how a request the
  // operator already got accepted:true for silently cancels itself on the next
  // boot. Every epoch comparison goes through here so the three places that
  // need it (journal, boot window, ack) cannot drift apart.
  static const uint32_t kMinValidEpoch = 1700000000u;
  static bool clockIsValid(uint32_t epoch) { return epoch >= kMinValidEpoch; }

  bool load();
  bool save();

  UpdateState state() const { return _state; }
  const char *releaseId() const { return _releaseId; }
  const char *requestId() const { return _requestId; }
  const char *reason() const { return _reason; }
  uint8_t bootAttempts() const { return _bootAttempts; }
  uint32_t leaseExpiresAt() const { return _leaseExpiresAt; }

  bool transition(UpdateState to, const char *releaseId, const char *reason);

  // A boot that came up in CONFIRMING is one more unproven attempt at this
  // image. Returns false once the ceiling is reached: the caller must roll back.
  bool noteBootAttempt();
  bool markBootConfirmed();

  // False when another request holds a live lease. nowEpoch is wall-clock
  // seconds (time(nullptr) after NTP; 0 means "clock unknown" and is refused).
  bool acquireLease(const char *requestId, const char *releaseId,
                    uint32_t nowEpoch, uint32_t ttlSeconds);
  void releaseLease();
  bool leaseLive(uint32_t nowEpoch) const;

  // ------------------------------------------------- resumable download state
  // The image is 1.3 MB and this device can afford exactly one TLS handshake per
  // boot, whose usable lifetime on the installed network is ~10 s. So the download
  // is split across boots: each boot appends a chunk to the inactive slot and the
  // next continues from where the last one durably committed.
  //
  // What has to survive the reboot is therefore three things: where the flash
  // writes stopped (`imageOffset`, always sector aligned), the signed manifest
  // itself (it cannot be re-fetched without spending the boot's one handshake, and
  // it must stay verified rather than trusted-by-reference), and a stall counter so
  // a link that carries nothing cannot reboot the chamber forever.

  // Bytes durably committed to the inactive slot. Sector aligned by contract: the
  // transport writes whole 4096-byte sectors, so resuming at this offset never
  // leaves a half-written sector behind.
  uint32_t imageOffset() const { return _imageOffset; }
  bool setImageOffset(uint32_t offset);

  uint8_t resumeStalls() const { return _resumeStalls; }
  // Called when a boot committed nothing. Returns the new count.
  uint8_t bumpResumeStall();
  // Called when a boot made progress.
  void resetResumeStalls();

  bool hasCachedManifest() const { return _manifest[0] != '\0'; }
  const char *cachedManifest() const { return _manifest; }
  // Only a manifest that passed signature validation may be cached; the journal
  // does not verify, it just refuses empty and oversized text.
  bool cacheManifest(const char *text, size_t len);

  // Drops offset, stall count and cached manifest. Called when a lease ends
  // (success, failure, expiry) so no orphan progress can be mistaken for the
  // continuation of a later request.
  void clearResume();

  // Clears state back to IDLE without touching the boot-attempt counter of the
  // image being abandoned.
  void reset();

private:
  UpdateState _state = UpdateState::IDLE;
  char _releaseId[kIdLen] = {0};
  char _requestId[kIdLen] = {0};
  char _reason[kReasonLen] = {0};
  char _manifest[kManifestLen] = {0};
  uint32_t _imageOffset = 0;
  // Set when the cached manifest changed and needs one write; keeps save() from
  // rewriting 1.6 KB on every state transition.
  bool _manDirty = false;
  uint8_t _resumeStalls = 0;
  uint8_t _bootAttempts = 0;
  uint32_t _leaseExpiresAt = 0;
};

extern const char *updateStateText(UpdateState s);

#endif // UPDATE_JOURNAL_H
