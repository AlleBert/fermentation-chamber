#!/usr/bin/env node
// Sign a firmware release manifest.
//
// The device pulls updates and verifies them against a committed public key, so
// this is the only place a release becomes installable. It deliberately knows
// nothing about GitHub or the device: it takes a built binary, produces the
// manifest, and signs it. The workflow composes those pieces.
//
// The signed bytes are NOT the JSON. See firmware/include/ReleaseManifest.h: both
// sides serialize the same fixed-order image, and a drift between the two
// serializers is exactly the failure a signature scheme cannot survive. GOLDEN_IMAGE
// below and the pinned digest in tests/host/test_main.cpp are the contract; run
// `node tools/sign-release.js --self-test` to check them.
//
// Usage:
//   node tools/sign-release.js --self-test
//   node tools/sign-release.js \
//     --bin firmware/.pio/build/esp32dev/firmware.bin \
//     --device-id chamber-001 --release-id 1.1.0 --version 1.1.0 \
//     --min-version 1.0.4 --chip esp32 \
//     --url https://github.com/owner/repo/releases/download/v1.1.0/firmware.bin \
//     --key "$RELEASE_SIGNING_KEY_PEM" --issued-at 1764000000 --ttl-days 7 \
//     --out dist/manifest.json
//   node tools/sign-release.js --verify --manifest dist/manifest.json --pubkey keys/release.pub.pem

'use strict';

const crypto = require('crypto');
const fs = require('fs');
const path = require('path');

const SCHEMA = 1;
const ALG = 'sha256';

const GOLDEN_MANIFEST = {
  schema: SCHEMA,
  deviceId: 'chamber-001',
  releaseId: '1.1.0',
  version: '1.1.0',
  chip: 'esp32',
  minVersion: '1.0.4',
  url: 'https://github.com/acme/chamber/releases/download/v1.1.0/firmware.bin',
  size: 1223893,
  sha256:
    '0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef',
  issuedAt: 1764000000,
  expiresAt: 1764604800,
};

const GOLDEN_IMAGE =
  'v1|deviceId=chamber-001|releaseId=1.1.0|version=1.1.0|chip=esp32|' +
  'minVersion=1.0.4|url=https://github.com/acme/chamber/releases/download/' +
  'v1.1.0/firmware.bin|size=1223893|sha256=' +
  GOLDEN_MANIFEST.sha256 +
  '|issuedAt=1764000000|expiresAt=1764604800';

// Same digest the firmware computes for the same image (pinned in the host suite).
const GOLDEN_DIGEST =
  '783e76e1244c05de3c47aa8ba6166650db8ee865d09988d5acc88ece2506e4aa';

function signingImage(m) {
  // Field order, separators and decimal formatting are the contract. An absent
  // optional field is the empty string, never omitted.
  return [
    'v1',
    `deviceId=${m.deviceId ?? ''}`,
    `releaseId=${m.releaseId ?? ''}`,
    `version=${m.version ?? ''}`,
    `chip=${m.chip ?? ''}`,
    `minVersion=${m.minVersion ?? ''}`,
    `url=${m.url ?? ''}`,
    `size=${m.size}`,
    `sha256=${m.sha256}`,
    `issuedAt=${m.issuedAt}`,
    `expiresAt=${m.expiresAt}`,
  ].join('|');
}

function digestOf(image) {
  return crypto.createHash(ALG).update(image, 'utf8').digest();
}

function sign(image, keyPem) {
  return crypto.sign(ALG, Buffer.from(image, 'utf8'), keyPem).toString('base64');
}

function verify(image, signatureB64, keyPem) {
  return crypto.verify(
    ALG,
    Buffer.from(image, 'utf8'),
    keyPem,
    Buffer.from(signatureB64, 'base64'),
  );
}

function sha256File(file) {
  return crypto.createHash('sha256').update(fs.readFileSync(file)).digest('hex');
}

function parseArgs(argv) {
  const out = { _: [] };
  for (let i = 0; i < argv.length; i++) {
    const a = argv[i];
    if (a === '--self-test') out.selfTest = true;
    else if (a === '--verify') out.verify = true;
    else if (a.startsWith('--')) {
      out[a.slice(2)] = argv[++i];
    } else out._.push(a);
  }
  return out;
}

function fail(msg) {
  console.error(`sign-release: ${msg}`);
  process.exit(1);
}

function selfTest() {
  const image = signingImage(GOLDEN_MANIFEST);
  if (image !== GOLDEN_IMAGE) {
    console.error('GOLDEN IMAGE MISMATCH\n got: %s\n exp: %s', image, GOLDEN_IMAGE);
    process.exit(1);
  }
  const digest = digestOf(image).toString('hex');
  if (digest !== GOLDEN_DIGEST) {
    console.error('GOLDEN DIGEST MISMATCH\n got %s\n exp %s', digest, GOLDEN_DIGEST);
    process.exit(1);
  }

  // A throwaway key pair, to prove the sign/verify round trip and that a single
  // changed byte breaks it. Nothing here touches a real signing key.
  const { privateKey, publicKey } = crypto.generateKeyPairSync('ec', {
    namedCurve: 'prime256v1',
  });
  const sig = sign(image, privateKey);
  if (!verify(image, sig, publicKey)) fail('round trip failed on the golden image');

  const tampered = image.replace('size=1223893', 'size=1223894');
  if (verify(tampered, sig, publicKey)) fail('a tampered size still verified');

  console.log('sign-release self-test OK');
  console.log(`  image  ${image.length} bytes`);
  console.log(`  digest ${digest}`);
  console.log('  signature round trip and tamper detection: pass');
}

function main() {
  const args = parseArgs(process.argv.slice(2));
  if (args.selfTest) return selfTest();

  if (args.verify) {
    const manifest = JSON.parse(fs.readFileSync(args.manifest, 'utf8'));
    const pub = fs.readFileSync(args.pubkey, 'utf8');
    const { signature, ...rest } = manifest;
    if (!verify(signingImage(rest), signature, pub)) fail('signature INVALID');
    if (rest.sha256 !== sha256File(args.bin)) {
      if (args.bin) fail('sha256 does not match the binary');
    }
    console.log('manifest signature valid');
    return;
  }

  for (const need of ['bin', 'device-id', 'version', 'url', 'key', 'out']) {
    if (!args[need]) fail(`missing --${need}`);
  }
  const bin = path.resolve(args.bin);
  const stat = fs.statSync(bin);
  if (!stat.isFile()) fail(`${bin} is not a file`);

  const now = Math.floor(Date.now() / 1000);
  const issuedAt = Number(args['issued-at'] ?? now);
  const ttlDays = Number(args['ttl-days'] ?? 7);
  const manifest = {
    schema: SCHEMA,
    deviceId: args['device-id'],
    releaseId: args['release-id'] ?? args.version,
    version: args.version,
    chip: args.chip ?? 'esp32',
    minVersion: args['min-version'] ?? '',
    url: args.url,
    size: stat.size,
    sha256: sha256File(bin),
    issuedAt,
    expiresAt: issuedAt + ttlDays * 86400,
  };

  const keyPem = args.key.includes('BEGIN')
    ? args.key
    : fs.readFileSync(args.key, 'utf8');
  manifest.signature = sign(signingImage(manifest), keyPem);

  fs.mkdirSync(path.dirname(path.resolve(args.out)), { recursive: true });
  fs.writeFileSync(args.out, JSON.stringify(manifest, null, 2) + '\n');
  // Report the fields, never the key material.
  console.log(
    JSON.stringify(
      {
        out: args.out,
        version: manifest.version,
        deviceId: manifest.deviceId,
        size: manifest.size,
        sha256: manifest.sha256,
        expiresAt: manifest.expiresAt,
      },
      null,
      2,
    ),
  );
}

main();
