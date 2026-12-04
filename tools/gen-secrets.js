#!/usr/bin/env node
/**
 * Generate firmware/include/secrets.h from .env.
 *
 * The repository must never contain credentials, and the firmware still needs
 * them as C macros, so .env (git-ignored) is the single place to put them and
 * this script produces the header.
 *
 *   node tools/gen-secrets.js                 # .env -> firmware/include/secrets.h
 *   node tools/gen-secrets.js --check         # validate only, write nothing
 *   node tools/gen-secrets.js --env X --out Y # custom paths (used by tests)
 *
 * Values are never printed: only key names and "set"/"missing" are reported.
 */

const crypto = require('crypto');
const fs = require('fs');
const path = require('path');

const ROOT = path.resolve(__dirname, '..');

const REQUIRED = [
    'WIFI_SSID',
    'WIFI_PASSWORD',
    'MQTT_BROKER_URL',
    'MQTT_BROKER_PORT',
    'MQTT_USERNAME',
    'MQTT_PASSWORD',
];

function parseArgs(argv) {
    const args = { env: path.join(ROOT, '.env'), out: path.join(ROOT, 'firmware', 'include', 'secrets.h'), check: false, ephemeral: false };
    for (let i = 2; i < argv.length; i++) {
        const a = argv[i];
        if (a === '--check') args.check = true;
        else if (a === '--ephemeral') args.ephemeral = true;
        else if (a === '--env') args.env = path.resolve(argv[++i]);
        else if (a === '--out') args.out = path.resolve(argv[++i]);
        else if (a === '--help' || a === '-h') {
            console.log('usage: node tools/gen-secrets.js [--check] [--ephemeral] [--env <file>] [--out <file>]');
            process.exit(0);
        } else {
            console.error(`gen-secrets: unknown argument ${a}`);
            process.exit(2);
        }
    }
    return args;
}

/** Minimal .env reader: KEY=VALUE, quotes optional, # comments, blank lines. */
function parseEnv(text) {
    const values = {};
    for (const rawLine of text.split(/\r?\n/)) {
        const line = rawLine.trim();
        if (!line || line.startsWith('#')) continue;

        const eq = line.indexOf('=');
        if (eq === -1) continue;

        const key = line.slice(0, eq).trim().replace(/^export\s+/, '');
        let value = line.slice(eq + 1).trim();

        if ((value.startsWith('"') && value.endsWith('"') && value.length > 1) ||
            (value.startsWith("'") && value.endsWith("'") && value.length > 1)) {
            value = value.slice(1, -1);
        }
        values[key] = value;
    }
    return values;
}

/** Escapes a value for a C string literal. */
function cString(value) {
    return `"${value.replace(/\\/g, '\\\\').replace(/"/g, '\\"')}"`;
}

/** Writes a key back into .env only if it currently has no value. */
function writeKeyBack(envPath, key, value) {
    let text = fs.readFileSync(envPath, 'utf8');
    const line = new RegExp(`^(\\s*${key}\\s*=).*$`, 'm');
    if (line.test(text)) {
        text = text.replace(line, `$1${value}`);
    } else {
        text += `\n${key}=${value}\n`;
    }
    fs.writeFileSync(envPath, text);
}

const args = parseArgs(process.argv);

// --ephemeral does not read .env at all, so a clean checkout (CI) must not be
// required to have one. Every other mode needs the file.
if (!args.ephemeral && !fs.existsSync(args.env)) {
    console.error(
        `gen-secrets: ${path.relative(ROOT, args.env)} not found.\n` +
        `  cp .env.example .env   then fill in the values.`
    );
    process.exit(1);
}

let env;

if (args.ephemeral) {
    // CI and clean checkouts need a header that compiles without ever having
    // seen a real credential. Values are random, an existing header is refused
    // (it may be the device's real one), and nothing is written back to .env.
    if (fs.existsSync(args.out)) {
        console.error(`gen-secrets: refusing to overwrite ${path.relative(ROOT, args.out)} with throwaway values (it may be real)`);
        process.exit(1);
    }
    const hex = (n) => crypto.randomBytes(n).toString('hex');
    env = {
        WIFI_SSID: 'ci-' + hex(4),
        WIFI_PASSWORD: hex(16),
        MQTT_BROKER_URL: hex(16) + '.s1.eu.hivemq.cloud',
        MQTT_BROKER_PORT: '8883',
        MQTT_USERNAME: 'ci-' + hex(4),
        MQTT_PASSWORD: hex(16),
        API_TOKEN: hex(16),
    };
    console.log('gen-secrets: EPHEMERAL values generated - not a provisioned device');
} else {
    env = parseEnv(fs.readFileSync(args.env, 'utf8'));
}

// --------------------------------------------------------------- validation
const missing = REQUIRED.filter((key) => !env[key]);
if (missing.length) {
    console.error('gen-secrets: missing values in .env:');
    for (const key of missing) console.error(`  - ${key}`);
    console.error('Fill them in and run again. Nothing was written.');
    process.exit(1);
}

if (/:\/\//.test(env.MQTT_BROKER_URL) || env.MQTT_BROKER_URL.includes('/')) {
    console.error(
        'gen-secrets: MQTT_BROKER_URL must be a bare hostname ' +
        '(no scheme, no port, no path). Nothing was written.'
    );
    process.exit(1);
}

if (!/^\d+$/.test(env.MQTT_BROKER_PORT)) {
    console.error('gen-secrets: MQTT_BROKER_PORT must be numeric. Nothing was written.');
    process.exit(1);
}

// ------------------------------------------------------------------- token
let generatedToken = false;
if (!env.API_TOKEN) {
    if (args.check) {
        console.error('gen-secrets: API_TOKEN is empty (a random one would be generated).');
        process.exit(1);
    }
    env.API_TOKEN = crypto.randomBytes(16).toString('hex');
    if (!args.ephemeral) writeKeyBack(args.env, 'API_TOKEN', env.API_TOKEN);
    generatedToken = true;
}

// ------------------------------------------------------------------ report
for (const key of [...REQUIRED, 'API_TOKEN']) {
    console.log(`  ${key.padEnd(18)} ${env[key] ? 'set' : 'missing'}`);
}
if (generatedToken && args.ephemeral) {
    console.log('  -> the token is throwaway: it exists so the build compiles');
} else if (generatedToken) {
    console.log(`  -> a new API_TOKEN was generated and written back to ${path.relative(ROOT, args.env)}`);
    console.log('     (read it from that file when the device UI asks for it)');
}

if (args.check) {
    console.log('gen-secrets: .env is valid; nothing written (--check)');
    process.exit(0);
}

// ------------------------------------------------------------------ header
const header = `// GENERATED FILE - DO NOT EDIT.
// Produced by tools/gen-secrets.js from ${path.relative(ROOT, args.env)}.
// This file is git-ignored; put values in .env instead.
//
// Every macro is #ifndef-guarded so PlatformIO -D overrides still win (that is
// how the wokwi environment injects dummy credentials).
#pragma once

#ifndef WIFI_SSID
#define WIFI_SSID ${cString(env.WIFI_SSID)}
#endif

#ifndef WIFI_PASSWORD
#define WIFI_PASSWORD ${cString(env.WIFI_PASSWORD)}
#endif

#ifndef MQTT_BROKER_URL
#define MQTT_BROKER_URL ${cString(env.MQTT_BROKER_URL)}
#endif

#ifndef MQTT_BROKER_PORT
#define MQTT_BROKER_PORT ${env.MQTT_BROKER_PORT}
#endif

#ifndef MQTT_USERNAME
#define MQTT_USERNAME ${cString(env.MQTT_USERNAME)}
#endif

#ifndef MQTT_PASSWORD
#define MQTT_PASSWORD ${cString(env.MQTT_PASSWORD)}
#endif

#ifndef API_TOKEN
#define API_TOKEN ${cString(env.API_TOKEN)}
#endif
`;

fs.mkdirSync(path.dirname(args.out), { recursive: true });
fs.writeFileSync(args.out, header);
console.log(`gen-secrets: wrote ${path.relative(ROOT, args.out)}`);
