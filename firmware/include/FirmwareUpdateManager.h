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
  // Fetch and return the raw manifest JSON. Returns false on any transport
  // error; the caller treats an unparsable body as BAD_JSON, not as a retry.
  virtual bool fetchManifest(char *buf, size_t cap, size_t &len) = 0;
  // Where to look. The manifest URL is derived from a build-time base plus the
  // device id; the image URL comes from the signed manifest itself.
  virtual void setUrls(const char *manifestUrl, const char *imageUrl) {
    (void)manifestUrl;
    (void)imageUrl;
  }
  // Open the image connection for the URL the manifest names. Called after the
  // manifest has been accepted, so a rejected manifest never opens a second
  // connection. Host fakes can treat this as a no-op.
  virtual bool openImage(const ReleaseManifest &m) {
    (void)m;
    return true;
  }
  // Begin writing the image of exactly `size` bytes to the inactive slot.
  virtual bool beginImage(uint32_t size) = 0;
  // >0 bytes stored into out, 0 when nothing arrived yet, -1 on error/EOF short
  // of the declared length.
  virtual int readChunk(uint8_t *out, size_t cap) = 0;
  virtual bool writeChunk(const uint8_t *buf, size_t len) = 0;
  // Verify the running hash against the manifest and mark the slot bootable.
  virtual bool endImage() = 0;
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

private:
  static bool s_isQuiescent(UpdateState s) {
    return s == UpdateState::IDLE || s == UpdateState::SUCCEEDED ||
           s == UpdateState::FAILED || s == UpdateState::CANCELLED ||
           s == UpdateState::ROLLED_BACK;
  }
  void stepPending(uint32_t nowEpoch);
  void stepDownloading();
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
  // A request that already failed a fetch this boot must not ask for another
  // reboot: see update().
  bool _attemptedThisBoot = false;
  bool _rebootForFetch = false;
};

// Defined in main.cpp so the MQTT and HTTP surfaces reach the same machine
// rather than each keeping their own idea of what is in flight.
extern UpdateJournal updateJournal;
extern FirmwareUpdateManager updateManager;

#endif // FIRMWARE_UPDATE_MANAGER_H
