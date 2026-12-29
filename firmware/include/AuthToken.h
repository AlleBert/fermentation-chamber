// Constant-time API-token comparison, in its own translation unit.
//
// tokenMatches() compares a caller-supplied candidate against the configured
// API_TOKEN secret without leaking timing information and without short-
// circuiting on the first differing byte. It fails closed: a null or empty
// candidate never matches, and an empty/unset API_TOKEN can never match.
//
// This header is self-sufficient: it does NOT require Config.h, Arduino or
// AsyncWebServer, so the host suite can compile AuthToken.cpp standalone.
// API_TOKEN is normally provided by Config.h / include/secrets.h or a
// -DAPI_TOKEN build flag; when nothing else has provided it, the guarded
// secrets header is pulled in and an empty fallback is used (fail closed).

#ifndef AUTH_TOKEN_H
#define AUTH_TOKEN_H

#ifndef API_TOKEN
#if defined(__has_include)
#if __has_include("secrets.h")
#include "secrets.h"
#endif
#endif
#ifndef API_TOKEN
#define API_TOKEN ""
#endif
#endif

// The one-argument form compares against the compiled API_TOKEN. The two-argument
// form compares against a caller-supplied secret, which is what the device uses at
// runtime (netconf.apiToken()): the token lives in NVS so an update built without
// it cannot change the recovery AP passphrase, and the comparison has to follow
// the stored value rather than whatever the binary was compiled with.
bool tokenMatches(const char *candidate);
bool tokenMatches(const char *candidate, const char *expected);

#endif // AUTH_TOKEN_H
