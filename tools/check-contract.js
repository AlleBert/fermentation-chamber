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

if (problems.length) {
    console.error('Contract drift detected:\n' + problems.map((p) => `  - ${p}`).join('\n'));
    process.exit(1);
}

console.log(
    `Contract OK: ${firmware.size} firmware paths, ${client.size} client paths, ` +
    `${doc.size} documented paths`
);
