#!/usr/bin/env node
/**
 * Contract drift check.
 *
 * The API surface is declared in three places that must agree:
 *   1. shared/api-contract.json   - the human-readable contract
 *   2. firmware/src/WebSrv.cpp    - the routes the device actually exposes
 *   3. webapp/src/api/client.ts   - the routes the UI actually calls
 *
 * This script extracts the `/api/...` paths from all three and fails when:
 *   - the UI calls a path the firmware does not expose
 *   - the contract documents a path the firmware does not expose
 *   - the firmware exposes a write path missing from the contract
 *
 * It compares paths, MQTT topics and the fields of the status payload across all
 * three declarations, plus a captured live fixture when one exists.
 *
 * Usage: node tools/check-contract.js   (from the repository root)
 */

const fs = require('fs');
const path = require('path');

const ROOT = path.resolve(__dirname, '..');
const PATHS = {
    contract: path.join(ROOT, 'shared', 'api-contract.json'),
    firmware: path.join(ROOT, 'firmware', 'src', 'WebSrv.cpp'),
    client: path.join(ROOT, 'webapp', 'src', 'api', 'client.ts'),
    types: path.join(ROOT, 'shared', 'types.ts'),
    apihandler: path.join(ROOT, 'firmware', 'src', 'APIHandler.cpp'),
    // MQTT topics are built here, not in WebSrv.cpp
    mqtt: path.join(ROOT, 'firmware', 'src', 'MqttManager.cpp'),
};

function read(file) {
    if (!fs.existsSync(file)) {
        console.error(`check-contract: missing file ${file}`);
        process.exit(2);
    }
    return fs.readFileSync(file, 'utf8');
}

// ---------------------------------------------------------------- contract
const contract = JSON.parse(read(PATHS.contract));
const contractPaths = new Set(
    Object.keys(contract.endpoints || {}).map((key) => key.split(' ').pop())
);

// ---------------------------------------------------------------- firmware
// Matches both route tables:  {"/api/x", &APIHandler::y}
// and explicit registrations: server.on("/api/x", HTTP_GET, ...)
const firmwareSource = read(PATHS.firmware);
const firmwarePaths = new Set(
    [...firmwareSource.matchAll(/"(\/api\/[A-Za-z0-9_\/-]*)"/g)].map((m) => m[1])
);

// ---------------------------------------------------------------- client
const clientSource = read(PATHS.client);
const clientPaths = new Set(
    [...clientSource.matchAll(/['"`](\/api\/[A-Za-z0-9_\/-]*)['"`]/g)].map((m) => m[1])
);

// Normalise parameterised client paths: /api/presets/${id} -> /api/presets
const normalise = (p) => p.replace(/\$\{[^}]*\}/g, '').replace(/\/$/, '');
const normalizeSet = (set) => new Set([...set].map(normalise));

const firmware = normalizeSet(firmwarePaths);
const client = normalizeSet(clientPaths);
const doc = normalizeSet(contractPaths);

const problems = [];

for (const p of client) {
    if (![...firmware].some((f) => p === f || p.startsWith(f + '/'))) {
        problems.push(`client calls ${p} but the firmware does not expose it`);
    }
}

const apiSource = read(PATHS.apihandler);
const mqttSource = read(PATHS.mqtt);

// ---------------------------------------------------------------- topics
// Topics come from firmware/src/MqttManager.cpp and from the webapp's own
// subscriptions and publishes.
// The MQTT surface lives in string concatenations in MqttManager.cpp, e.g.
//   String("chamber/") + identity.deviceId() + "/set"
// and in the webapp as `chamber/${deviceId}/...`. Both are compared against the
// contract's `topics` section, with the device id normalised to a placeholder.
const topicFromConcat = (src) => {
    const found = new Set();
    const re = /"chamber\/"\)\s*\+[^;]*?\+\s*"([A-Za-z0-9_\/-]+)"/g;
    for (const m of src.matchAll(re)) found.add(`chamber/<deviceId>${m[1]}`);
    const re2 = /"chamber\/"\)\s*\+\s*identity\.deviceId\(\)\s*\+\s*"([A-Za-z0-9_\/-]+)"/g;
    for (const m of src.matchAll(re2)) found.add(`chamber/<deviceId>${m[1]}`);
    return found;
};

const firmwareTopics = topicFromConcat(mqttSource);
const clientTopics = new Set(
    [...clientSource.matchAll(/[`'"]chamber\/\$\{[^}]+\}([A-Za-z0-9_\/-]+)[`'"]/g)]
        .map((m) => `chamber/<deviceId>${m[1]}`)
);
// The webapp subscribes with a wildcard; treat chamber/+ as chamber/<deviceId>.
for (const m of clientSource.matchAll(/['"]chamber\/\+([A-Za-z0-9_\/-]+)['"]/g))
    clientTopics.add(`chamber/<deviceId>${m[1]}`);

const contractTopics = new Set(Object.keys(contract.topics || {}));

// ------------------------------------------------------- field-level status
// Three declarations of the same payload: what the firmware writes, what the
// client's types say exists, and what the contract documents. Comparing only the
// paths left eleven field-level drifts invisible (a UI reading status.fan while no
// firmware emits it, `rssi` flat in one place and under `wifi` in another).
const topLevelKeys = (src, fnName) => {
    const at = src.indexOf(fnName);
    if (at < 0) return null;
    // stop at the next top-level function definition
    const rest = src.slice(at, at + 6000);
    const keys = new Set();
    for (const m of rest.matchAll(/(?:doc|statusDoc)\["([A-Za-z0-9_]+)"\]\s*=/g))
        keys.add(m[1]);
    for (const m of rest.matchAll(/createNestedObject\("([A-Za-z0-9_]+)"\)/g))
        keys.add(m[1]);
    return keys;
};

const nestedKeys = (src, fnName, parent) => {
    const at = src.indexOf(fnName);
    if (at < 0) return null;
    const rest = src.slice(at, at + 6000);
    const decl = new RegExp(`${parent}\[["']([A-Za-z0-9_]+)["']\]`);
    const keys = new Set();
    for (const m of rest.matchAll(new RegExp(`${parent}\["([A-Za-z0-9_]+)"\]`, "g")))
        keys.add(m[1]);
    void decl;
    return keys;
};

// One function body, found by brace matching: a fixed slice would bleed into the
// handlers below and report their keys as the status payload's.
const bodyOf = (src, signature) => {
    const at = src.indexOf(signature);
    if (at < 0) return '';
    const open = src.indexOf('{', at);
    let depth = 0;
    for (let i = open; i < src.length; i++) {
        if (src[i] === '{') depth++;
        else if (src[i] === '}') {
            depth--;
            if (depth === 0) return src.slice(at, i + 1);
        }
    }
    return src.slice(at);
};

const apiStatusFn = bodyOf(apiSource, 'String APIHandler::getStatusJson');
const mqttStatusFn = bodyOf(mqttSource, 'void MqttManager::publishStatus');

const emittedRest = new Set();
for (const m of apiStatusFn.matchAll(/doc\["([A-Za-z0-9_]+)"\]\s*=/g)) emittedRest.add(m[1]);
for (const m of apiStatusFn.matchAll(/createNested(?:Object|Array)\("([A-Za-z0-9_]+)"\)/g)) emittedRest.add(m[1]);

const emittedMqtt = new Set();
for (const m of mqttStatusFn.matchAll(/doc\["([A-Za-z0-9_]+)"\]\s*=/g)) emittedMqtt.add(m[1]);
for (const m of mqttStatusFn.matchAll(/createNested(?:Object|Array)\("([A-Za-z0-9_]+)"\)/g)) emittedMqtt.add(m[1]);

const typesSrc = read(PATHS.types);
const statusBlock = typesSrc.slice(typesSrc.indexOf('export interface SystemStatus'));
const statusBody = statusBlock.slice(0, statusBlock.indexOf('\n}'));
const typed = new Set();
for (const m of statusBody.matchAll(/^\s{4}([A-Za-z_]+)\??:/gm)) typed.add(m[1]);

const documentedFields = new Set(
    Object.keys((contract.endpoints['GET /api/status'] || {}).response || {})
);

const docTopicFields = new Set(
    Object.keys(((contract.topics || {})['chamber/<deviceId>/status'] || {}).schema || {})
);

const rel = (label, a, b, nameA, nameB) => {
    for (const k of a) if (!b.has(k)) problems.push(`${label}: ${nameA} has \`${k}\` but ${nameB} does not`);
};

rel('status fields', typed, emittedRest, 'shared/types.ts SystemStatus', 'GET /api/status');
rel('status fields', emittedRest, typed, 'GET /api/status', 'shared/types.ts SystemStatus');
rel('status fields', documentedFields, emittedRest, 'api-contract GET /api/status', 'the firmware');
rel('status fields', emittedRest, documentedFields, 'the firmware', 'api-contract GET /api/status');
rel('mqtt status', emittedMqtt, docTopicFields, 'chamber/<id>/status', 'api-contract topics');

for (const p of doc) {
    if (![...firmware].some((f) => p === f || p.startsWith(f + '/'))) {
        problems.push(`contract documents ${p} but the firmware does not expose it`);
    }
}

const documented = (p) =>
    [...doc].some((d) => p === d || p.startsWith(d + '/') || d.startsWith(p + '/'));

for (const p of firmware) {
    // Read-only endpoints must still be documented; write endpoints too.
    if (!documented(p)) {
        problems.push(`firmware exposes ${p} but the contract does not document it`);
    }
}

// Topics are matched exactly after normalising the id segment, because a
// renamed topic silently breaks a dashboard that is still subscribed.
const normTopic = (s) => s.replace(/\/\+\//g, '/<deviceId>/').replace(/<[^>]+>/g, '<id>');
const fwT = new Set([...firmwareTopics].map(normTopic));
const clT = new Set([...clientTopics].map(normTopic));
const ctT = new Set([...contractTopics].map(normTopic));

for (const topic of fwT)
    if (!ctT.has(topic))
        problems.push(`firmware publishes/subscribes topic ${topic} but the contract does not document it`);
for (const topic of clT)
    if (!ctT.has(topic))
        problems.push(`webapp uses topic ${topic} but the contract does not document it`);
for (const topic of ctT)
    if (!fwT.has(topic) && !clT.has(topic))
        problems.push(`contract documents topic ${topic} that neither side uses`);

// Golden fixture: a real GET /api/status body, captured by verify-wokwi.sh.
// Absent is a loud skip, not a silent pass: without it the field check above only
// compares three declarations of the schema and never the bytes a device sent.
const fixtureFile = path.join(ROOT, 'tests', 'fixtures', 'status.json');
if (fs.existsSync(fixtureFile)) {
    let fixture;
    try {
        fixture = JSON.parse(read(fixtureFile));
    } catch (e) {
        problems.push(`tests/fixtures/status.json is not valid JSON: ${e.message}`);
        fixture = null;
    }
    if (fixture && typeof fixture === 'object') {
        for (const k of Object.keys(fixture)) {
            if (!emittedRest.has(k))
                problems.push(`fixture has \`${k}\` but getStatusJson() no longer emits it`);
        }
        for (const k of emittedRest) {
            if (!(k in fixture))
                problems.push(`getStatusJson() emits \`${k}\` but the captured fixture lacks it`);
        }
    }
    console.error(
        `check-contract: fixture ${path.relative(ROOT, fixtureFile)} compared ` +
        `(${Object.keys(fixture || {}).length} keys)`
    );
} else {
    console.error(
        'check-contract: SKIP fixture comparison - tests/fixtures/status.json is ' +
        'absent. Run `bash tools/verify-wokwi.sh` against a live gateway to capture it.'
    );
}

// The signing key the devices are built against lives in the repository, so a
// missing or mismatched public key is contract drift: it decides whether an
// update is installable or silently refused by every device at once.
const pubPemFile = path.join(ROOT, 'keys', 'release.pub.pem');
const keyHdr = path.join(ROOT, 'firmware', 'include', 'ReleasePublicKeyData.h');
if (!fs.existsSync(pubPemFile) || !fs.existsSync(keyHdr)) {
    problems.push('release signing public key missing (run: node tools/init-signing.js)');
} else {
    const pem = fs.readFileSync(pubPemFile, 'utf8');
    const hdr = fs.readFileSync(keyHdr, 'utf8');
    const body = pem.replace(/-----[^-]+-----/g, '').replace(/\s/g, '');
    if (!hdr.includes('RELEASE_PUBLIC_KEY_PEM') || body.length < 80)
        problems.push('ReleasePublicKeyData.h embeds no public key');
    else if (!hdr.includes(body.slice(0, 40)))
        problems.push('ReleasePublicKeyData.h does not match keys/release.pub.pem');
}

if (problems.length) {
    console.error('Contract drift detected:\n' + problems.map((p) => `  - ${p}`).join('\n'));
    process.exit(1);
}

console.log(
    `Contract OK: ${firmware.size} firmware paths, ${client.size} client paths, ` +
    `${doc.size} documented paths, ${ctT.size} topics`
);
