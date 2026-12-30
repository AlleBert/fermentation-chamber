#!/usr/bin/env node
// Guard the firmware trust bundle against the one thing that silently kills it.
//
// This (pre-DSA) ESP32 cannot complete an RSA-4096 signature verification. It
// does not fail loudly: the handshake returns X509_CERT_VERIFY_FAILED ~120 ms
// in, with 47 KB of contiguous heap free, so it looks exactly like a bad CA
// bundle or a dead network. Measured on silicon, 2026-12-08, with env:tlsprobe:
//
//   anchor GTS Root R1 (RSA-4096)  -> verify FAILED
//   anchor GTS WR1     (RSA-2048)  -> verify OK, 3 of 3, GET 200
//
// The same wall ended the GitHub-release OTA path (Let's Encrypt "Generation Y"
// terminates in an RSA-4096 root). So the size of a key in root_ca is a
// correctness property of this firmware, not a taste question, and adding a
// bigger anchor must fail a build rather than a device that is already in a
// fermentation chamber at someone's house.
//
// Usage: node tools/check-ca-bundle.js [path/to/MqttManager.cpp]
//
// There are TWO bundles here on purpose (broker anchors in root_ca, update-host
// anchors in update_ca). One shared list was measured to fail the update
// handshake with X509 at maxblock 47092 while the broker connected on the same
// heap in the same second; parsing cost per anchor is real on this core. Both
// lists are checked, and both must exist: a silently dropped bundle would take
// the guard offline exactly when it is needed.

const crypto = require('crypto');
const fs = require('fs');
const path = require('path');

const MAX_RSA_BITS = 2048;
const source = process.argv[2] || path.join(__dirname, '..', 'firmware', 'src', 'MqttManager.cpp');

const text = fs.readFileSync(source, 'utf8');
const BUNDLES = ['root_ca', 'update_ca'];
const pems = [];
for (const name of BUNDLES) {
  const match = text.match(
    new RegExp(`const char \\*${name} = R"EOF\\(\\n([\\s\\S]*?)\\)EOF";`)
  );
  if (!match) {
    console.error(`check-ca-bundle: no ${name} bundle found in ${source}`);
    process.exit(1);
  }
  const found = match[1].match(/-----BEGIN CERTIFICATE-----[\s\S]*?-----END CERTIFICATE-----/g) || [];
  if (found.length === 0) {
    console.error(`check-ca-bundle: ${name} is empty`);
    process.exit(1);
  }
  for (const pem of found) pems.push({ name, pem });
}

let failed = 0;
for (const { name, pem } of pems) {
  let cert;
  try {
    cert = new crypto.X509Certificate(pem);
  } catch (err) {
    console.error(`  INVALID PEM in ${name}: ${err.message}`);
    failed += 1;
    continue;
  }
  const key = cert.publicKey;
  const type = key.asymmetricKeyType;
  const bits = key.asymmetricKeyDetails?.modulusLength ?? (type === 'ec' ? key.asymmetricKeyDetails?.namedCurve : 'n/a');
  const cn = (cert.subject.match(/CN=([^\n]+)/) || [, '(none)'])[1].trim();
  const selfIssued = cert.issuer === cert.subject;

  // An intermediate as an anchor is deliberate here (see the comment in
  // MqttManager.cpp): it is what keeps the chain away from a 4096-bit root
  // verification. Report it, do not reject it.
  const note = selfIssued ? 'root' : 'intermediate anchor';
  if (type === 'rsa' && Number(bits) > MAX_RSA_BITS) {
    console.error(`  REJECT  ${name}/${cn}: rsa-${bits} > rsa-${MAX_RSA_BITS} (${note})`);
    failed += 1;
  } else {
    console.log(`  ok      ${name}/${cn}: ${type}-${bits} (${note})`);
  }
}

if (failed > 0) {
  console.error(`check-ca-bundle: ${failed} anchor(s) cannot be verified on this core.`);
  console.error('Anchor the intermediate that signs the leaf instead (e.g. GTS WR1, not GTS Root R1),');
  console.error('or move the host to a chain that stays at or below RSA-2048.');
  process.exit(1);
}
console.log(`check-ca-bundle: ${pems.length} anchors across ${BUNDLES.length} bundles, all verifiable on classic ESP32.`);
