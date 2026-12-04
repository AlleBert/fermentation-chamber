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
        else if (a === '--self-test') args.selfTest = true;
        else if (a === '--verify') args.verify = true;
        else if (a === '--env') args.env = path.resolve(argv[++i]);
        else if (a === '--out') args.out = path.resolve(argv[++i]);
        else if (a === '--help' || a === '-h') {
            console.log('usage: node tools/gen-secrets.js [--check|--verify|--ephemeral|--self-test] [--env <file>] [--out <file>]');
            process.exit(0);
        } else {
            console.error(`gen-secrets: unknown argument ${a}`);
            process.exit(2);
        }
    }
    return args;
}

/** Minimal .env reader: KEY=VALUE, quotes optional, # comments, blank lines. */
function parseEnv(text, problems = []) {
    const values = {};
    for (const rawLine of text.split(/\r?\n/)) {
        const line = rawLine.trim();
        if (!line || line.startsWith('#')) continue;

        const eq = line.indexOf('=');
        if (eq === -1) continue;

        const key = line.slice(0, eq).trim().replace(/^export\s+/, '');
        let value = line.slice(eq + 1).trim();

        // An inline comment belongs to the file, not to the secret. `WIFI_SSID="X"
        // Change this` used to survive verbatim into the macro, which produced a
        // firmware looking for a network literally named `"X" // Change this`.
        const comment = value.search(/\s(\/\/|#)/);
        if (comment > 0) value = value.slice(0, comment).trim();

        const quoted = value.length > 1 &&
            ((value[0] === '"' && value.endsWith('"')) || (value[0] === "'" && value.endsWith("'")));
        if (quoted) value = value.slice(1, -1);
        else if (value[0] === '"' || value[0] === "'")
            problems.push(`${key}: valore aperto con ${value[0]} ma non chiuso - togli le virgolette`);

        values[key] = value;
    }
    return values;
}

/**
 * Renders a value as a C string literal. A value containing a quote or a
 * backslash is REJECTED rather than escaped: escaping would happily produce a
 * working macro out of `"DOMOTICA" // Change this`, which is exactly how a
 * firmware ended up hunting for a network with that as its SSID.
 */
function cString(key, value, problems) {
    if (/[\"]/.test(value)) {
        problems.push(`${key}: contiene virgolette o backslash -scrivi il valore nudo, senza virgolette e senza commenti`);
        return '""';
    }
    return `"${value}"`;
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

/** The anti-poison rules for a generated header, as a function so --self-test
 * can pin them. Backslashes are never legitimate here. Pasting is what poisons:
 * a comment introduced by whitespace, or a value opening with `//`. A `#` or `/`
 * mid-value is NOT poison -- WPA2-PSK and SSIDs allow printable ASCII, and the
 * first version of this rule rejected a real router key for containing `#`,
 * which teaches people to stop trusting the checker. */
function headerPoison(src) {
    const bad = [];
    for (const key of ['WIFI_SSID', 'WIFI_PASSWORD', 'MQTT_BROKER_URL', 'MQTT_USERNAME', 'MQTT_PASSWORD', 'API_TOKEN']) {
        const m = src.match(new RegExp(`#define\\s+${key}\\s+"([^"]*)"`, 'm'));
        if (!m) { bad.push(`${key}: nessuna definizione trovata`); continue; }
        const raw = m[1];
        if (raw.includes('\\'))
            bad.push(`${key}: macro avvelenata (backslash) -> ${JSON.stringify(raw.slice(0, 40))}`);
        if (/\s\/\/|\s#|^\/\//.test(raw))
            bad.push(`${key}: commento incollato sopravvissuto -> ${JSON.stringify(raw.slice(0, 40))}`);
        if (raw.startsWith('"') || raw.endsWith('"'))
            bad.push(`${key}: virgolette annidate -> ${JSON.stringify(raw.slice(0, 40))}`);
    }
    const port = src.match(/#define\s+MQTT_BROKER_PORT\s+(\S+)/);
    if (!port || !/^\d+$/.test(port[1])) bad.push('MQTT_BROKER_PORT non numerico');
    const url = src.match(/#define\s+MQTT_BROKER_URL\s+"([^"]*)"/);
    if (url && url[1] && /:\/\/|\/|:/.test(url[1])) bad.push('MQTT_BROKER_URL contiene scheme/path/porta');
    return bad;
}

if (args.verify) {
    // Reads the header a device was actually built from and proves it is not
    // poisoned. The field incident came from a header containing
    // `\"DOMOTICA\" // Change this`: valid C, an unusable network name, and a
    // build that passed every other check.
    if (!fs.existsSync(args.out)) {
        console.error(`gen-secrets: ${path.relative(ROOT, args.out)} non esiste`);
        process.exit(1);
    }
    const src = fs.readFileSync(args.out, 'utf8');
    const bad = headerPoison(src);
    if (bad.length) {
        console.error('gen-secrets: header NON verificato:');
        for (const b of bad) console.error(`  - ${b}`);
        process.exit(1);
    }
    console.log('gen-secrets: header verificato, nessun valore avvelenato');
    process.exit(0);
}

if (args.selfTest) {
    // Pinned regressions. The bug that motivated this: a .env line copied from the
    // old Config.h comment carried `"DOMOTICA" // Change this` straight into the
    // macro, and the device looked for a network with that literal name.
    const cases = [
        { line: 'WIFI_SSID="DOMOTICA" // Change this', want: 'DOMOTICA' },
        { line: 'WIFI_SSID=DOMOTICA  # rete di casa', want: 'DOMOTICA' },
        { line: 'WIFI_PASSWORD="1234567890"', want: '1234567890' },
        { line: "WIFI_PASSWORD='1234567890' // old", want: '1234567890' },
        { line: 'MQTT_USERNAME=Elena', want: 'Elena' },
    ];
    let bad = 0;
    for (const c of cases) {
        const errs = [];
        const got = parseEnv(c.line, errs)[Object.keys(parseEnv(c.line, errs))[0]];
        if (got !== c.want) { console.error(`FAIL ${c.line}  ->  ${JSON.stringify(got)}  want ${JSON.stringify(c.want)}`); bad++; }
    }
    // An unterminated quote cannot be repaired: it has to be reported, and the
    // raw value must not be handed to the header as if it were clean.
    const probed = [];
    const opened = parseEnv('WIFI_SSID="DOMOTICA', probed);
    if (!probed.length) { console.error('FAIL: unterminated quote must be reported'); bad++; }
    if (opened.WIFI_SSID && !opened.WIFI_SSID.startsWith('"')) {
        console.error('FAIL: unterminated quote silently normalised');
        bad++;
    }
    if (cString('X', 'a\"b', []) !== '""') { console.error('FAIL: quote inside value must be rejected'); bad++; }
    // '#' and '/' mid-value are legitimate WPA2 characters. Pin both halves: the
    // parser keeps them, and headerPoison must not cry wolf (the over-strict
    // first version flagged a real router key and made people distrust --verify).
    const hashErrs = [];
    const kept = parseEnv('WIFI_PASSWORD=p#ss/1234', hashErrs);
    if (kept.WIFI_PASSWORD !== 'p#ss/1234') { console.error('FAIL: mid-value # must survive parsing'); bad++; }
    const cleanHeader = ['WIFI_SSID', 'WIFI_PASSWORD', 'MQTT_USERNAME', 'MQTT_PASSWORD', 'API_TOKEN']
        .map(k => `#define ${k} "p#ss/1"`).join('\n')
        + '\n#define MQTT_BROKER_URL "broker.example"'
        + '\n#define MQTT_BROKER_PORT 8883';
    if (headerPoison(cleanHeader).length) { console.error('FAIL: legit # flagged as poison'); bad++; }
    const pastedHeader = cleanHeader.replace('#define WIFI_SSID "p#ss/1"', '#define WIFI_SSID "p#ss/1 // Change this"');
    if (!headerPoison(pastedHeader).length) { console.error('FAIL: pasted comment not flagged'); bad++; }
    process.exit(bad === 0 ? (console.log('gen-secrets self-test OK'), 0) : 1);
}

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
    const envProblems = [];
    env = parseEnv(fs.readFileSync(args.env, 'utf8'), envProblems);
    if (envProblems.length) {
        console.error('gen-secrets: .env ha valori malformati:');
        for (const e of envProblems) console.error(`  - ${e}`);
        console.error('Nothing was written.');
        process.exit(1);
    }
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
const shapeProblems = [];
const STRING_KEYS = {
    WIFI_SSID: [1, 32],
    WIFI_PASSWORD: [8, 63],
    MQTT_BROKER_URL: [1, 128],
    MQTT_USERNAME: [1, 64],
    MQTT_PASSWORD: [1, 128],
    API_TOKEN: [32, 128],
};
for (const [key, [min, max]] of Object.entries(STRING_KEYS)) {
    const v = env[key] || '';
    if (v.length < min || v.length > max)
        shapeProblems.push(`${key}: lunghezza ${v.length}, ammessa ${min}-${max}`);
    cString(key, v, shapeProblems);
}
if (shapeProblems.length) {
    console.error('gen-secrets: valori non validi in .env (il firmware non si connetterebbe):');
    for (const e of shapeProblems) console.error(`  - ${e}`);
    console.error('Nothing was written.');
    process.exit(1);
}

const header = `// GENERATED FILE - DO NOT EDIT.
// Produced by tools/gen-secrets.js from ${path.relative(ROOT, args.env)}.
// This file is git-ignored; put values in .env instead.
//
// Every macro is #ifndef-guarded so PlatformIO -D overrides still win (that is
// how the wokwi environment injects dummy credentials).
#pragma once

#ifndef WIFI_SSID
#define WIFI_SSID ${cString('WIFI_SSID', env.WIFI_SSID, [])}
#endif

#ifndef WIFI_PASSWORD
#define WIFI_PASSWORD ${cString('WIFI_PASSWORD', env.WIFI_PASSWORD, [])}
#endif

#ifndef MQTT_BROKER_URL
#define MQTT_BROKER_URL ${cString('MQTT_BROKER_URL', env.MQTT_BROKER_URL, [])}
#endif

#ifndef MQTT_BROKER_PORT
#define MQTT_BROKER_PORT ${env.MQTT_BROKER_PORT}
#endif

#ifndef MQTT_USERNAME
#define MQTT_USERNAME ${cString('MQTT_USERNAME', env.MQTT_USERNAME, [])}
#endif

#ifndef MQTT_PASSWORD
#define MQTT_PASSWORD ${cString('MQTT_PASSWORD', env.MQTT_PASSWORD, [])}
#endif

#ifndef API_TOKEN
#define API_TOKEN ${cString('API_TOKEN', env.API_TOKEN, [])}
#endif
`;

fs.mkdirSync(path.dirname(args.out), { recursive: true });
fs.writeFileSync(args.out, header);
console.log(`gen-secrets: wrote ${path.relative(ROOT, args.out)}`);
