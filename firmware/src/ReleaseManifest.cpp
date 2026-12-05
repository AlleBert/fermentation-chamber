#include "ReleaseManifest.h"

#include <ArduinoJson.h>
#include <cctype>

#ifdef ARDUINO_ARCH_ESP32
#include <mbedtls/sha256.h>
#else
// The host harness has no mbedtls headers to link against, so it builds the
// digest with this compact implementation. The golden vectors in tests/host pin
// it against the published SHA-256 values, which is what makes the signing image
// comparable between tools/sign-release.js (Node crypto) and the device
// (mbedtls): three implementations of one function, two of them checked.
namespace {

struct Sha256Ctx {
  uint32_t h[8];
  uint64_t bits = 0;
  uint8_t buf[64];
  size_t len = 0;
};

const uint32_t K[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u,
    0x923f82a4u, 0xab1c5ed5u, 0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u,
    0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u, 0xe49b69c1u, 0xefbe4786u,
    0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u,
    0x06ca6351u, 0x14292967u, 0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u,
    0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u, 0xa2bfe8a1u, 0xa81a664bu,
    0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au,
    0x5b9cca4fu, 0x682e6ff3u, 0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u,
    0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u,
};

inline uint32_t rotr(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

void sha256Block(Sha256Ctx &c, const uint8_t *p) {
  uint32_t w[64];
  for (int i = 0; i < 16; i++)
    w[i] = ((uint32_t)p[i * 4] << 24) | ((uint32_t)p[i * 4 + 1] << 16) |
           ((uint32_t)p[i * 4 + 2] << 8) | (uint32_t)p[i * 4 + 3];
  for (int i = 16; i < 64; i++) {
    uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
    uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
    w[i] = w[i - 16] + s0 + w[i - 7] + s1;
  }
  uint32_t a = c.h[0], b = c.h[1], cc = c.h[2], d = c.h[3];
  uint32_t e = c.h[4], f = c.h[5], g = c.h[6], hh = c.h[7];
  for (int i = 0; i < 64; i++) {
    uint32_t S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
    uint32_t ch = (e & f) ^ ((~e) & g);
    uint32_t t1 = hh + S1 + ch + K[i] + w[i];
    uint32_t S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
    uint32_t mj = (a & b) ^ (a & cc) ^ (b & cc);
    uint32_t t2 = S0 + mj;
    hh = g; g = f; f = e; e = d + t1; d = cc; cc = b; b = a; a = t1 + t2;
  }
  c.h[0] += a; c.h[1] += b; c.h[2] += cc; c.h[3] += d;
  c.h[4] += e; c.h[5] += f; c.h[6] += g; c.h[7] += hh;
}

void sha256(const uint8_t *data, size_t len, uint8_t out[32]) {
  Sha256Ctx c;
  c.h[0] = 0x6a09e667u; c.h[1] = 0xbb67ae85u; c.h[2] = 0x3c6ef372u;
  c.h[3] = 0xa54ff53au; c.h[4] = 0x510e527fu; c.h[5] = 0x9b05688cu;
  c.h[6] = 0x1f83d9abu; c.h[7] = 0x5be0cd19u;
  size_t i = 0;
  for (; i + 64 <= len; i += 64)
    sha256Block(c, data + i);
  uint8_t tail[128];
  size_t rem = len - i;
  std::memcpy(tail, data + i, rem);
  tail[rem] = 0x80;
  size_t padded = rem + 1;
  size_t total = (padded <= 56) ? 64 : 128;
  std::memset(tail + padded, 0, total - padded);
  uint64_t bits = (uint64_t)len * 8u;
  for (int k = 0; k < 8; k++)
    tail[total - 1 - k] = (uint8_t)((bits >> (8 * k)) & 0xffu);
  sha256Block(c, tail);
  if (total == 128)
    sha256Block(c, tail + 64);
  for (int k = 0; k < 8; k++) {
    out[k * 4] = (uint8_t)(c.h[k] >> 24);
    out[k * 4 + 1] = (uint8_t)(c.h[k] >> 16);
    out[k * 4 + 2] = (uint8_t)(c.h[k] >> 8);
    out[k * 4 + 3] = (uint8_t)c.h[k];
  }
}

} // namespace
#endif

#include <cstring>

namespace {

const int kSchemaVersion = 1;

bool copyField(char *dst, size_t cap, JsonObjectConst root, const char *key,
               bool &missing) {
  missing = true;
  if (!root.containsKey(key))
    return false;
  JsonVariantConst v = root[key];
  if (v.is<const char *>()) {
    const char *s = v.as<const char *>();
    size_t n = std::strlen(s);
    if (n >= cap)
      return false; // refuse rather than sign a truncated field
    std::strncpy(dst, s, cap - 1);
    dst[cap - 1] = '\0';
    missing = false;
    return true;
  }
  return false;
}

// An absent optional string participates in the image as the empty string, so
// the two signers can never disagree about "missing" versus "empty".
void readString(char *dst, size_t cap, JsonObjectConst root, const char *key,
               bool &present) {
  dst[0] = '\0';
  present = false;
  if (!root.containsKey(key))
    return;
  JsonVariantConst v = root[key];
  if (!v.is<const char *>())
    return;
  const char *s = v.as<const char *>();
  if (std::strlen(s) >= cap)
    return;
  std::strncpy(dst, s, cap - 1);
  dst[cap - 1] = '\0';
  present = true;
}

} // namespace

bool buildSigningImage(const ReleaseManifest &m, char *out, size_t capacity) {
  const int written = std::snprintf(
      out, capacity,
      "v1|deviceId=%s|releaseId=%s|version=%s|chip=%s|minVersion=%s|url=%s|"
      "size=%lu|sha256=%s|issuedAt=%lu|expiresAt=%lu",
      m.deviceId, m.releaseId, m.version, m.chip, m.minVersion, m.url,
      (unsigned long)m.size, m.sha256Hex, (unsigned long)m.issuedAt,
      (unsigned long)m.expiresAt);
  return written > 0 && (size_t)written < capacity;
}

void signingImageDigest(const ReleaseManifest &m, uint8_t digest[32]) {
  char image[704];
  if (!buildSigningImage(m, image, sizeof(image))) {
    std::memset(digest, 0, 32);
    return;
  }
#ifdef ARDUINO_ARCH_ESP32
  mbedtls_sha256((const unsigned char *)image, std::strlen(image), digest, 0);
#else
  sha256((const uint8_t *)image, std::strlen(image), digest);
#endif
}

const char *manifestStatusText(ManifestStatus s) {
  switch (s) {
  case ManifestStatus::OK:
    return "ok";
  case ManifestStatus::BAD_JSON:
    return "malformed manifest";
  case ManifestStatus::BAD_SIGNATURE:
    return "signature does not match";
  case ManifestStatus::WRONG_DEVICE:
    return "manifest addressed to another device";
  case ManifestStatus::EXPIRED:
    return "manifest expired";
  case ManifestStatus::TOO_OLD:
    return "version not newer than installed";
  case ManifestStatus::INCOMPATIBLE:
    return "build targets another chip";
  case ManifestStatus::NOT_YET_VALID:
    return "manifest not yet valid (clock?)";
  }
  return "unknown";
}

bool isPlainVersion(const char *s) {
  // Only dot-separated numeric components. A suffix like "-beta" would sort by
  // its leading number and silently pass a monotonicity check, which is the one
  // property that keeps a device from downgrading itself.
  if (!s || !*s)
    return false;
  bool anyDigit = false;
  for (const char *c = s; *c; c++) {
    if (*c >= '0' && *c <= '9') {
      anyDigit = true;
    } else if (*c != '.') {
      return false;
    }
  }
  if (!anyDigit || s[0] == '.' || s[std::strlen(s) - 1] == '.')
    return false;
  for (const char *c = s; *c; c++)
    if (*c == '.' && (c == s || c[-1] == '.'))
      return false;
  return true;
}

bool compareVersions(const char *a, const char *b, int &result) {
  result = 0;
  if (!isPlainVersion(a) || !isPlainVersion(b))
    return false;

  while (true) {
    unsigned long va = 0, vb = 0;
    const char *pa = a, *pb = b;

    while (*a && *a >= '0' && *a <= '9') {
      va = va * 10UL + (unsigned long)(*a - '0');
      a++;
    }
    while (*b && *b >= '0' && *b <= '9') {
      vb = vb * 10UL + (unsigned long)(*b - '0');
      b++;
    }
    if (a == pa || b == pb)
      return false; // an empty component is not a version

    if (va != vb) {
      result = va > vb ? 1 : -1;
      return true;
    }
    const bool endA = (*a == '\0');
    const bool endB = (*b == '\0');
    if (endA && endB)
      return true;
    if (endA || endB) {
      // "1.2" vs "1.2.0": fewer components means older.
      result = endA ? -1 : 1;
      return true;
    }
    if (*a != '.' || *b != '.')
      return false; // only dot-separated numeric components are understood
    a++;
    b++;
  }
}

ManifestStatus validateReleaseManifest(const char *json, size_t len,
                                      uint32_t nowEpoch,
                                      const char *expectedDeviceId,
                                      const char *expectedChip,
                                      const char *currentVersion,
                                      ReleaseManifest &out,
                                      SignatureVerifier verify, void *ctx) {
  if (json == nullptr || len == 0)
    return ManifestStatus::BAD_JSON;

  DynamicJsonDocument doc(2048);
  if (deserializeJson(doc, json, len) != DeserializationError::Ok)
    return ManifestStatus::BAD_JSON;
  if (!doc.is<JsonObjectConst>())
    return ManifestStatus::BAD_JSON;

  const JsonObjectConst root = doc.as<JsonObjectConst>();

  if (!root.containsKey("schema") || !root["schema"].is<int>() ||
      root["schema"].as<int>() != kSchemaVersion)
    return ManifestStatus::BAD_JSON;

  ReleaseManifest m;
  m.schema = kSchemaVersion;

  bool ok = true;
  bool present = false;
  ok = copyField(m.deviceId, sizeof(m.deviceId), root, "deviceId", present) && ok;
  ok = copyField(m.releaseId, sizeof(m.releaseId), root, "releaseId", present) && ok;
  ok = copyField(m.version, sizeof(m.version), root, "version", present) && ok;
  ok = copyField(m.chip, sizeof(m.chip), root, "chip", present) && ok;
  ok = copyField(m.url, sizeof(m.url), root, "url", present) && ok;
  ok = copyField(m.sha256Hex, sizeof(m.sha256Hex), root, "sha256", present) && ok;
  ok = copyField(m.signatureBase64, sizeof(m.signatureBase64), root, "signature",
                 present) && ok;
  readString(m.minVersion, sizeof(m.minVersion), root, "minVersion", present);

  if (!root.containsKey("size") || !root["size"].is<uint32_t>() ||
      !root.containsKey("issuedAt") || !root["issuedAt"].is<uint32_t>() ||
      !root.containsKey("expiresAt") || !root["expiresAt"].is<uint32_t>())
    return ManifestStatus::BAD_JSON;

  m.size = root["size"];
  m.issuedAt = root["issuedAt"];
  m.expiresAt = root["expiresAt"];

  if (!ok || m.signatureBase64[0] == '\0')
    return ManifestStatus::BAD_JSON;

  // sha256 must be 64 hex characters: anything else cannot match a download.
  if (std::strlen(m.sha256Hex) != 64)
    return ManifestStatus::BAD_JSON;
  for (const char *c = m.sha256Hex; *c; c++)
    if (!std::isxdigit((unsigned char)*c))
      return ManifestStatus::BAD_JSON;

  // Everything the crypto covers must be checked after the signature, or an
  // attacker can probe the policy with unsigned documents.
  uint8_t digest[32];
  signingImageDigest(m, digest);
  if (verify == nullptr || !verify(digest, sizeof(digest), m.signatureBase64, ctx))
    return ManifestStatus::BAD_SIGNATURE;

  // Signed and addressed to us. Now the policy.
  if (std::strcmp(m.deviceId, expectedDeviceId) != 0)
    return ManifestStatus::WRONG_DEVICE;
  if (std::strcmp(m.chip, expectedChip) != 0)
    return ManifestStatus::INCOMPATIBLE;
  if (m.size == 0)
    return ManifestStatus::BAD_JSON;

  if ((uint32_t)(nowEpoch - m.issuedAt) > 3650u * 86400u && nowEpoch < m.issuedAt)
    return ManifestStatus::NOT_YET_VALID;
  if (nowEpoch > m.expiresAt)
    return ManifestStatus::EXPIRED;

  int cmp = 0;
  if (!compareVersions(m.version, currentVersion, cmp) || cmp <= 0)
    return ManifestStatus::TOO_OLD;

  // The installed firmware must be at least the floor the release assumes:
  // skipping across a migration would leave the new image reading NVS keys that
  // no longer exist.
  if (m.minVersion[0] != '\0') {
    int floorCmp = 0;
    if (!compareVersions(currentVersion, m.minVersion, floorCmp) ||
        floorCmp < 0)
      return ManifestStatus::TOO_OLD;
  }

  out = m;
  return ManifestStatus::OK;
}
