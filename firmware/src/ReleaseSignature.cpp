// ECDSA-P256/SHA-256 verification over the canonical signing image.
//
// The policy lives in ReleaseManifest.cpp and is host-tested with an injected
// verifier; this is the one line of cryptography the device actually runs. It
// returns false for anything it cannot do - no compiled key, malformed base64,
// short signature, wrong curve - because "cannot verify" and "invalid" must mean
// the same thing here.

#include "ReleaseManifest.h"

#include "ReleasePublicKey.h"
#include <cstring>

#ifdef ARDUINO_ARCH_ESP32
#include <mbedtls/base64.h>
#include <mbedtls/pk.h>

namespace {

int b64Decode(const char *in, uint8_t *out, size_t cap, size_t &written) {
  size_t slen = strlen(in);
  int rc = mbedtls_base64_decode(out, cap, &written, (const unsigned char *)in,
                                 slen);
  return rc;
}

} // namespace

bool verifyReleaseSignature(const uint8_t *digest, size_t digestLen,
                            const char *signatureB64, void *) {
  if (digest == nullptr || digestLen != 32)
    return false;
  const char *pem = RELEASE_PUBLIC_KEY_PEM;
  if (pem[0] == '\0' || !signatureB64 || signatureB64[0] == '\0')
    return false;

  mbedtls_pk_context pk;
  mbedtls_pk_init(&pk);
  const int parseRc = mbedtls_pk_parse_public_key(
      &pk, (const unsigned char *)pem, strlen(pem) + 1);
  if (parseRc != 0) {
    mbedtls_pk_free(&pk);
    return false;
  }

  uint8_t sig[80]; // a P-256 DER signature is at most ~72 bytes
  size_t sigLen = 0;
  if (b64Decode(signatureB64, sig, sizeof(sig), sigLen) != 0 || sigLen == 0) {
    mbedtls_pk_free(&pk);
    return false;
  }

  const int rc = mbedtls_pk_verify(&pk, MBEDTLS_MD_SHA256, digest, 32, sig,
                                   sigLen);
  mbedtls_pk_free(&pk);
  return rc == 0;
}

#else

// Host build: the suite injects its own verifier, and this one never runs. It
// exists so linking does not depend on a preprocessor coincidence.
bool verifyReleaseSignature(const uint8_t *, size_t, const char *, void *) {
  return false;
}

#endif // ARDUINO_ARCH_ESP32
