// Signed release manifest: parse, then decide.
//
// The device pulls an update; it never accepts a push. That makes this struct the
// only thing standing between a compromised broker (or a rogue GitHub release)
// and the heater's power supply, so every field is checked before a single byte is
// downloaded, and nothing here touches the network or flash: it is a pure function
// over a buffer, which is what lets the host suite drive every rejection path.
//
// Signature scheme
// ----------------
// The signed bytes are NOT the JSON document. JSON has no canonical form you can
// rely on across a JS and a C serializer (key order, number formatting, escapes),
// and a mismatch there means a release that verifies on one side and not the
// other. Instead both signers serialize the SAME fixed-order, fixed-separator
// image, defined by buildSigningImage() below and reproduced in
// tools/sign-release.js, and sign its SHA-256 with ECDSA over P-256:
//
//   v1|deviceId=<id>|releaseId=<r>|version=<v>|chip=<c>|minVersion=<m>|
//   url=<u>|size=<n>|sha256=<hex>|issuedAt=<epoch>|expiresAt=<epoch>
//
// No whitespace, no omitted fields (an absent optional field is the empty
// string), fields in exactly this order, `size`/`issuedAt`/`expiresAt` in plain
// decimal. A golden fixture of this image is asserted on both sides.
//
// Crypto binding
// --------------
// validateReleaseManifest() takes a verifier callback. The host suite injects a
// stub so the policy paths (device, expiry, monotonicity, size, chip, schema) are
// all testable; the firmware passes the mbedtls implementation. Splitting it this
// way is deliberate: the ECDSA primitive is library code that a host harness
// cannot relink, and the dangerous logic is what happens around it.

#ifndef RELEASE_MANIFEST_H
#define RELEASE_MANIFEST_H

#include <Arduino.h>
#include <cstddef>
#include <cstdint>

enum class ManifestStatus : uint8_t {
  OK = 0,
  BAD_JSON,
  BAD_SIGNATURE,
  WRONG_DEVICE,
  EXPIRED,
  TOO_OLD,
  INCOMPATIBLE,
  NOT_YET_VALID,
};

struct ReleaseManifest {
  int schema = 0;
  char deviceId[40] = {0};
  char releaseId[32] = {0};
  char version[24] = {0};
  char chip[16] = {0};
  char minVersion[24] = {0};
  char url[256] = {0};
  uint32_t size = 0;
  char sha256Hex[65] = {0};
  uint32_t issuedAt = 0;
  uint32_t expiresAt = 0;
  char signatureBase64[160] = {0};
};

// Returns false when the buffer is too small (the caller must not sign a
// truncated image - it would verify against different bytes).
bool buildSigningImage(const ReleaseManifest &m, char *out, size_t capacity);

// Digest of that image. Kept separate so the firmware and the tests agree on
// exactly what was signed.
void signingImageDigest(const ReleaseManifest &m, uint8_t digest[32]);

typedef bool (*SignatureVerifier)(const uint8_t *digest, size_t digestLen,
                                  const char *signatureBase64, void *ctx);

// Parse and decide. No I/O. `nowEpoch` is seconds since the Unix epoch as the
// device understands it (time(nullptr) after NTP).
ManifestStatus validateReleaseManifest(const char *json, size_t len,
                                      uint32_t nowEpoch,
                                      const char *expectedDeviceId,
                                      const char *expectedChip,
                                      const char *currentVersion,
                                      ReleaseManifest &out,
                                      SignatureVerifier verify, void *ctx);

// Human-readable status, for the log and the ack.
const char *manifestStatusText(ManifestStatus s);

// Compare "1.2.10" with "1.2.9": <0, 0, >0. Non-numeric input is not a version.
// Returns false when either side fails to parse.
bool compareVersions(const char *a, const char *b, int &result);

// Implemented in ReleaseSignature.cpp (mbedtls on the device, always false on
// the host). Pass this to validateReleaseManifest() for a real check.
bool verifyReleaseSignature(const uint8_t *digest, size_t digestLen,
                            const char *signatureBase64, void *ctx);

#endif // RELEASE_MANIFEST_H
