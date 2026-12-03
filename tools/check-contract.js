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
 * It is deliberately a path-level check (no field-level comparison yet), so it
 * is cheap to run in CI and has no false positives on payload shape.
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

const firmwareTopics = topicFromConcat(read(PATHS.mqtt));
const clientTopics = new Set(
    [...clientSource.matchAll(/[`'"]chamber\/\$\{[^}]+\}([A-Za-z0-9_\/-]+)[`'"]/g)]
        .map((m) => `chamber/<deviceId>${m[1]}`)
);
// The webapp subscribes with a wildcard; treat chamber/+ as chamber/<deviceId>.
for (const m of clientSource.matchAll(/['"]chamber\/\+([A-Za-z0-9_\/-]+)['"]/g))
    clientTopics.add(`chamber/<deviceId>${m[1]}`);

const contractTopics = new Set(Object.keys(contract.topics || {}));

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

if (problems.length) {
    console.error('Contract drift detected:\n' + problems.map((p) => `  - ${p}`).join('\n'));
    process.exit(1);
}

console.log(
    `Contract OK: ${firmware.size} firmware paths, ${client.size} client paths, ` +
    `${doc.size} documented paths, ${ctT.size} topics`
);
