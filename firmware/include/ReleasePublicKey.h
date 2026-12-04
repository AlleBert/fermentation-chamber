// The public half of the release signing key, compiled into the firmware.
//
// It is EMPTY in this repository on purpose: the key pair is created once by the
// device owner (docs/DEPLOYMENT.md) and the private half never enters git. With
// no key compiled in, every manifest is refused and no update can be installed by
// anyone - which is the safe direction for a missing file, not an accident to
// ship past.
//
// Do not fetch this at run time. A verification key that arrives over the network
// is the thing an attacker already controls.

#ifndef RELEASE_PUBLIC_KEY_H
#define RELEASE_PUBLIC_KEY_H

// The generated header is committed. If it is missing (a fresh clone before
// `node tools/init-signing.js` was ever run) the key stays empty and every
// manifest is refused: an unsigned-by-accident build is not possible.
#if __has_include("ReleasePublicKeyData.h")
#include "ReleasePublicKeyData.h"
#else
#warning "no ReleasePublicKeyData.h - firmware will refuse every firmware update"
#endif

#ifndef RELEASE_PUBLIC_KEY_PEM
#define RELEASE_PUBLIC_KEY_PEM ""
#endif

#endif // RELEASE_PUBLIC_KEY_H
