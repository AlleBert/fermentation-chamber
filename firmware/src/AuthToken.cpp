// Constant-time API-token comparison.
//
// Standalone translation unit: depends only on <string.h> and <stdint.h>, no
// Arduino / AsyncWebServer / Config.h, so it can be built and tested in
// isolation (see tests/host). See AuthToken.h for the contract.
//
// Fails closed. Compares lengths first, then XOR-accumulates every byte of a
// length-matched candidate into a volatile accumulator with no early exit, so
// the work done for a wrong candidate does not depend on where it differs.
// A separate translation unit plus `volatile` keeps a flag-based optimiser
// (e.g. -flto) from folding the loop or eliding intermediate writes.

#include "AuthToken.h"

#include <stdint.h>
#include <string.h>

bool tokenMatches(const char *candidate) {
  return tokenMatches(candidate, API_TOKEN);
}

bool tokenMatches(const char *candidate, const char *expected) {

  // Fail closed: an unset/empty secret can never authorize, and a null or
  // empty candidate can never match.
  if (expected == nullptr || expected[0] == '\0')
    return false;
  if (candidate == nullptr)
    return false;

  const size_t expectedLen = strlen(expected);
  const size_t candidateLen = strlen(candidate);

  // Compare lengths first; a different-length candidate is rejected outright
  // and is never read past its own NUL terminator.
  if (candidateLen != expectedLen)
    return false;

  volatile uint8_t diff = 0;
  for (size_t i = 0; i < expectedLen; ++i) {
    diff = (uint8_t)(diff | ((uint8_t)candidate[i] ^ (uint8_t)expected[i]));
  }
  return diff == 0;
}
