#!/usr/bin/env node
// Checks that a produced manifest describes the binary that was just built.
// Does NOT verify the signature (that needs the public key and is what
// sign-release.js --verify does); this is the CI consistency gate.
'use strict';
const fs = require('fs');
const crypto = require('crypto');

const args = {};
for (let i = 2; i < process.argv.length; i++) {
  if (process.argv[i].startsWith('--')) args[process.argv[i].slice(2)] = process.argv[++i];
}

const manifest = JSON.parse(fs.readFileSync(args.manifest, 'utf8'));
const bin = fs.readFileSync(args.bin);
const sha256 = crypto.createHash('sha256').update(bin).digest('hex');

function die(msg) {
  console.error(`manifest invalid: ${msg}`);
  process.exit(1);
}

if (manifest.schema !== 1) die(`unsupported schema ${manifest.schema}`);
if (manifest.size !== bin.length) die(`size ${manifest.size} != ${bin.length}`);
if (manifest.sha256 !== sha256) die('sha256 does not match the binary');
if (args['device-id'] && manifest.deviceId !== args['device-id'])
  die(`deviceId ${manifest.deviceId} != ${args['device-id']}`);
if (manifest.chip !== 'esp32') die(`chip ${manifest.chip} is not esp32`);
if (!(manifest.expiresAt > manifest.issuedAt)) die('expiry is not after issue');
if (typeof manifest.signature !== 'string' || manifest.signature.length < 16)
  die('signature missing');
if (!/^\d+\.\d+\.\d+$/.test(manifest.version)) die('version is not x.y.z');

console.log(`manifest consistent: v${manifest.version} for ${manifest.deviceId}, ${manifest.size} bytes`);
