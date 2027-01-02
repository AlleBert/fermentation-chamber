// Device-pull firmware updates: state machine, deferral, rollback.
//
// The device asks for a manifest, verifies it, downloads straight into the
// inactive app slot, reboots, runs a self-test, and confirms or rolls back.
// Nothing is pushed to it and no listening network port is involved - the only
// LAN-exposed surface remains the web UI.
//
// The transport is an interface. Two reasons: the host suite can drive every
// transition (including "the link died at 40 %") without a socket, and the
// state machine is where the safety lies - the TLS details are somebody else's
// tested code. What must never happen is a half-written slot being rebooted into.
//
// Deferral is a rule, not a courtesy: an update is refused while a program is
// running, while an autotune holds the heater, or while the safety latch is set.
// A deferred request keeps its lease and retries on the next poll; it is not
// dropped, and it is not performed.

#ifndef FIRMWARE_UPDATE_MANAGER_H
#define FIRMWARE_UPDATE_MANAGER_H

#include "ControlLogic.h"
#include "ReleaseManifest.h"
#include "SafetyManager.h"
#include "UpdateJournal.h"

class UpdateTransport {
public:
  virtual ~UpdateTransport() {}
  // Reserve everything the slot writer needs, BEFORE the first byte of HTTPS.
  //
  // On the device this is the Updater's 4096-byte page buffer, and the ordering
  // is not stylistic: after one TLS handshake exists, internal DRAM can no longer
  // produce a contiguous 4 KB block even though the allocator reports a 38.9 KB
  // largest free block (measured 2026-12-27 - pre-handshake malloc(8192) succeeds,
  // post-handshake malloc(4096) returns NULL, psram=0, integrity ok). So the
  // reservation has to happen while the heap is still unfragmented, which is
  // before the manifest is even fetched. A host fake has no such constraint.
  virtual bool beginAttempt() { return true; }
  // Fetch and return the raw manifest JSON. Returns false on any transport
  // error; the caller treats an unparsable body as BAD_JSON, not as a retry.
  virtual bool fetchManifest(char *buf, size_t cap, size_t &len) = 0;
  // Where to look. The manifest URL is derived from a build-time base plus the
  // device id; the image URL comes from the signed manifest itself.
  virtual void setUrls(const char *manifestUrl, const char *imageUrl) {
    (void)manifestUrl;
    (void)imageUrl;
  }
  // Open the image stream for the URL the manifest names, starting at
  // `fromOffset` (HTTP Range). Called only after the manifest has been accepted, so
  // a rejected manifest never opens a connection. fromOffset is always a 4096-byte
  // boundary, which is what makes resuming safe: the sector at that offset is
  // rewritten whole, so a boot that died mid-sector never leaves a half-written one.
  // Host fakes can treat this as a no-op.
  virtual bool openImage(const ReleaseManifest &m, uint32_t fromOffset) {
    (void)m;
    (void)fromOffset;
    return true;
  }
  // The HTTP status of the last failed openImage(), or a negative number when the
  // request never got an answer. >=400 or a Range-ignoring 200 is a DETERMINISTIC
  // refusal: the host answered and said no, and rebooting will not change its mind.
  // A negative code is the link dying, which is exactly what a resume was built for.
  virtual int openStatus() const { return -1; }
  // Begin writing the image of exactly `size` bytes to the inactive slot.
  virtual bool beginImage(uint32_t size) = 0;
  // Bytes durably committed to the inactive slot, rounded down to a sector
  // boundary. This - not bytesWritten() - is what gets persisted and resumed from:
  // anything still sitting in the transport's partial-sector buffer dies with the
  // reboot and is simply re-fetched.
  virtual uint32_t committedOffset() const = 0;
  // Close the network side, keep the slot position. Used when a chunk budget is
  // spent and the rest should happen on the next boot.
  virtual void closeStream() {}
  // >0 bytes stored into out, 0 when nothing arrived yet, -1 on error/EOF short
  // of the declared length.
  virtual int readChunk(uint8_t *out, size_t cap) = 0;
  virtual bool writeChunk(const uint8_t *buf, size_t len) = 0;
  // Why the last writeChunk failed, when it did: a peer serving more than the
  // requested Range is a different event from a flash that refuses to write, and the
  // journal reason an operator reads has to name the right one. Checked only after a
  // failed writeChunk.
  virtual bool overLength() const { return false; }
  // Finish the slot: flush any partial block and close the OTA sequence. Does NOT
  // make the slot bootable - that is the manager's decision, after the digest
  // below has been checked against the signed manifest.
  virtual bool endImage() = 0;
  // Lowercase hex SHA-256 of every byte that reached the slot, written into
  // out[65]. The manager compares it with the manifest's sha256 and only then
  // calls markBootable(). Putting the comparison here (rather than inside the
  // transport) is what makes the check testable without a socket or a flash chip.
  virtual bool imageDigestHex(char *out, size_t cap) = 0;
  // Point otadata at the staged slot. Called only for a verified image.
  virtual bool markBootable() = 0;
  virtual void abortImage() = 0;
  virtual uint32_t bytesWritten() const = 0;
};

class FirmwareUpdateManager {
public:
  void begin(UpdateJournal *journal, ControlLogic *control,
             SafetyManager *safety, UpdateTransport *transport,
             SignatureVerifier verify = nullptr, void *verifyCtx = nullptr);

  // An operator asked for this release. False when another request holds a live
  // lease or the journal cannot be written.
  bool request(const char *requestId, const char *releaseId,
               uint32_t nowEpoch, uint32_t ttlSeconds);

  // Drives the state machine. Call from loop() with millis() and, when the clock
  // is known, time(nullptr).
  void update(unsigned long nowMs, uint32_t nowEpoch);

  // Once a TLS session has existed this boot, the heap can no longer hold
  // another handshake: the OTA host's RSA-2048 chain needs ~47 KB contiguous and
  // a device with a broker session in its history has 38.9 KB (measured on
  // silicon - env:tlsprobe). Tearing the session down does not give the block
  // back, so the only reliable fetch window is before the broker connects. Call
  // this from the TLS owner when a handshake succeeds.
  void notifyTlsSessionStarted();
  void markTlsSessionUsed();

  // A verified image is sitting in the inactive slot with otadata pointing at it:
  // main() must reboot, but only once the chamber is quiescent.
  bool rebootToApply() const { return _rebootToApply; }
  // A pending request that cannot be served in this boot: main() reboots (when
  // the chamber is quiescent), and setup() runs the fetch in the clean window.
  bool rebootForFetch() const { return _rebootForFetch; }

  // Read-only availability: the newest manifest the device could install, from
  // its own periodic poll. The dashboard shows this and never infers it.
  const char *availableRelease() const { return _availableRelease; }
  const char *availableVersion() const { return _availableVersion; }
  const char *availabilityReason() const { return _availabilityReason; }

  UpdateState state() const { return _journal ? _journal->state()
                                              : UpdateState::IDLE; }
  const ReleaseManifest &manifest() const { return _manifest; }

  // Why an update is not running right now, "" when nothing blocks it.
  const char *deferralReason(uint32_t nowEpoch) const;

  // Called from setup() when the journal came up in CONFIRMING: run the
  // self-test, then either confirm or schedule the rollback.
  bool resumeAfterReboot();

  // Self-test: sensor produced a reading, LittleFS mounted, NVS readable, and
  // one control cycle completed. Deliberately does NOT switch a load on.
  bool selfTest();

  bool checkAvailability(uint32_t nowEpoch);

  // True when `computed` is the same SHA-256 as `expected`: 64 hex nibbles,
  // case-insensitive, no early exit on mismatch. Exposed for the host suite - it
  // is the gate between "bytes in flash" and "device boots from them".
  static bool digestsMatch(const char *computed, const char *expected);
  static char lowerNibble(char c);

 public:
  // Declared size of the manifest this boot validated (cached or fetched), 0 if
  // none. With journal.imageOffset() it is the download progress an operator
  // can watch; reporting a size the boot never saw would be a guess.
  uint32_t manifestSize() const { return _haveManifest ? _manifest.size : 0u; }

private:
  static bool s_isQuiescent(UpdateState s) {
    return s == UpdateState::IDLE || s == UpdateState::SUCCEEDED ||
           s == UpdateState::FAILED || s == UpdateState::CANCELLED ||
           s == UpdateState::ROLLED_BACK;
  }
  void stepPending(uint32_t nowEpoch);
  // Whether a staged image may be booted into right now: unlike a request, this
  // is not gated on the lease (the bytes are already verified and the slot is
  // already selected), only on the chamber not being busy.
  bool applyBlocked() const;
  // One chunk of the image over this boot's single TLS session. May complete,
  // advance partially (the next boot continues from the journal offset) or fail.
  void runDownloadSession(uint32_t nowEpoch);
  // A transient network failure is the same event as a chunk that committed nothing:
  // slot bytes already there stay valid, the lease stays live, and the next boot
  // retries. Only a run of UPDATE_MAX_RESUME_STALLS zero-progress boots declares the
  // host dead. Failing on the FIRST refusal is what cost the chamber 671744 bytes of
  // delivered image when one beacon loss killed a reused session between requests.
  void retryNextBoot(const char *reason);
  // True when retryNextBoot scheduled this boot's successor. The per-request brake
  // in update() must not veto that reboot: the brake exists to stop a bad RELEASE
  // from looping reboots within one boot, but a budgeted retry IS the recovery
  // mechanism for transient network death, and vetoing it strands the job until the
  // lease expires with the heap already restored for nothing.
  // True when NVS still holds a signed manifest for a live request, i.e. this boot
  // resumes instead of starting over.
  bool resumableSession() const;
  void stepVerifying();

  // Injected so the host suite can drive the machine without mbedtls. The
  // firmware passes the real ECDSA verifier; leaving it null means nothing is
  // ever installed, which is the safe direction for a mistake.
  SignatureVerifier _verifySignature = nullptr;
  void *_verifyCtx = nullptr;

  UpdateJournal *_journal = nullptr;
  ControlLogic *_control = nullptr;
  SafetyManager *_safety = nullptr;
  UpdateTransport *_transport = nullptr;

  ReleaseManifest _manifest;
  char _availableRelease[32] = {0};
  char _availableVersion[24] = {0};
  char _availabilityReason[64] = {0};
  unsigned long _lastAvailabilityMs = 0;
  bool _availabilityKnown = false;
  uint8_t _chunk[1024];
  bool _haveManifest = false;
  bool _tlsSessionSeen = false;
  // The request that already consumed this boot's one TLS session. Used to refuse
  // rebooting again for the SAME request while still honouring a new one - see
  // update() and docs/DEPLOYMENT.md.
  char _lastAttemptedId[32] = {0};
  bool _rebootToApply = false;
  // True only while this call stack is inside the fetch/pump. A restored journal
  // saying DOWNLOADING with _pumping false can only mean the transfer died with
  // the previous boot - see update()'s reconciliation.
  bool _pumping = false;
  bool _rebootForFetch = false;
  bool _retryScheduled = false;
};

// Defined in main.cpp so the MQTT and HTTP surfaces reach the same machine
// rather than each keeping their own idea of what is in flight.
extern UpdateJournal updateJournal;
extern FirmwareUpdateManager updateManager;

#endif // FIRMWARE_UPDATE_MANAGER_H
