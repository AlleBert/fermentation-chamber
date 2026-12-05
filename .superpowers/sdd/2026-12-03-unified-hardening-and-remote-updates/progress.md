# SDD ledger — plan: docs/superpowers/plans/2026-12-03-unified-hardening-and-remote-updates.md

Branch `hardening/security-transport-safety`, base for the plan = `55716b4`.
Isolation: already in a linked worktree (not main). Suite commands available:
`make -C tests/host run` (13 tests / 47 checks green at start), `bash
tools/run-tests.sh` (T01,T02,T03,T06 green), `node tools/check-contract.js`,
`pio run -e esp32dev` (Flash 84.2%), `pio run -e wokwi`.

## Pre-flight scan

### Task pairs sharing a file or interface

| Pair | Produces vs consumes | Finding | Ruling |
|---|---|---|---|
| 1 ↔ 23 | T1 deletes the OTA upload UI in `Settings.tsx`; T23 adds `UpdatePanel.tsx` there | No conflict; strictly ordered | Keep plan order. |
| 4 ↔ 14 | T4 replaces the sync lambda's inline I/O with a flag; T14 replaces that flag with `ApiQueue` | T4's flag is throwaway work | **Ruling:** T4 does the minimal cache fix (read `getLastTemperature`, skip when unhealthy) and explicitly leaves the flag; T14 owns the queue. Costs nothing if wrong. |
| 6 ↔ 11 ↔ 16 | all three edit `main.cpp` loop and `SafetyManager` | Sequential on the same region | Keep order 6 → 11 → 16; each must keep `SafetyManager::tick(temp, rh, healthy, nowMs)`. |
| 8 ↔ 17 | T8 makes setters return `bool`; T17 adds one validation helper for both transports | T17 must build on T8's return path | Keep order 8 → 17. |
| 11 ↔ 12 ↔ 13 | T11 folds the humidity autotune into `LoopController`; T13 deletes that autotune | **Real defect in the plan order:** T11 is told to preserve a stub that T13 removes | **Ruling: run Task 13 before Task 11.** T11 then carries no autotune code at all. Cheaper and removes a rewrite. |
| 11 ↔ 11b | 11b asserts `realizedDuty()` against a VCD waveform | Interface exists after 11 | Keep order. |
| 12 ↔ 19 ↔ 22 | 12 measures the release image and may change partitions; 19 gates CI on size; 22 writes slots | Consistent chain | Keep order; 19 and 22 must read 12's recorded number. |
| 13 ↔ 24 | 13 changes contract responses (501); 24 adds field-level drift checks | 24 must run after 13 | Keep order. |
| 2 ↔ 12-step6 ↔ CI | 2 makes a missing `API_TOKEN` a compile `#error`; 12 adds an `esp32dev` job to CI on a clean checkout with no `secrets.h` | **Real conflict: CI would not build** | **Ruling:** the `#error` fires unless `ALLOW_EMPTY_TOKEN=1` is passed; the `wokwi` env and any CI job that has no secret pass it, and that build prints the loud warning. Without this the plan mandates a red CI. |
| 20 ↔ 19 | both define the canonical manifest bytes | Signature must be byte-identical across TS and C | Golden fixture file shared: `tests/fixtures/manifest-signed.json`, asserted by both sides. |
| 21 ↔ 22 | journal states consumed by the manager | Consistent | Keep order. |
| 23 ↔ 25 | 23 adds the update request to `MqttContext`; 25 rewrites that store and its `publish()` contract | **Plan order is wrong:** 25 changes `publish()` to return `bool`, which 23 depends on | **Ruling: run Task 25 before Task 23.** T23 then builds on the reducer and the boolean `publish()`. |
| 27 | hardware bring-up, credential rotation, bench and field tests | Cannot be executed by an agent: no board access, no HiveMQ console, no router | **Ruling:** T27 is delivered as an operator runbook with results fields left blank, not as agent work. Stop and ask only at the push/merge gate. |

### Per-task self-consistency

| Task | Checks | Result |
|---|---|---|
| 1 | adds a boot-line assertion + deletes routes; contract updated in the same task | coherent |
| 2 | `#error` vs the wokwi env | see ruling above |
| 3 | extracts a parser to make it host-testable | coherent |
| 5 | adds a gitleaks rule that matches `Config.h`'s own empty defaults | **Fix:** rule must exclude `Config.h` and `.env.example`; the plan already says so |
| 7 | step numbering after the insert | checked, 1-6 contiguous |
| 9 | screenshot "differs" assertion | **Ruling:** compare decoded pixels with a threshold, not file bytes — byte-diff on a PNG is unstable |
| 10 | `realizedDuty()` defined here, used in 11b | coherent |
| 11 | five named tests + window guard + integral reset | coherent |
| 12 | "FAIL on all four" then lists four tests | coherent |
| 13 | removes `H_AT_*` that 11 would otherwise inherit | handled by the ordering ruling |
| 16 | `armed` persisted yet re-arm required every boot | **Check the apparent contradiction:** `armed` must NOT be trusted across a boot; persist the *setpoints*, always require re-arm. Task 16's test `rearm_is_required_again_after_each_boot` pins this |
| 18 | tests then format-on-failure step | coherent |
| 19 | permissions step before verification | coherent |
| 21 | lease fields added after the state enum | coherent |
| 22 | hardware-only steps 5 | **Ruling:** steps 1-4 are agent work behind a build flag; step 5 is the operator's bench run, recorded as pending |
| 24 | must fail on the current tree before fixing | coherent (that is the point) |
| 26 | deletes `isConnected()` and fixes rollover-adjacent code | coherent |
| 27 | see ruling above | pending operator |

### Spec reachability
The plan names a spec (`2026-12-03-remote-firmware-updates.md`); it is present and
read. Its sections 3 and 5 are deliberately overridden by the plan's "Update
method" (device pull, no Vercel service), which is recorded in both files.

Task 1: dispatching implementer (BASE 850b1d2, model opencode-go/glm-5.4)

Task 1: implementer DONE_WITH_CONCERNS (commit 3f894f4, 16 files +49/-231).
  TDD evidence: T01 RED (exit 42, ArduinoOTA present) -> GREEN (boot line x1, ArduinoOTA x0).
  esp32dev + wokwi SUCCESS, Contract OK 21/15/21, host 13/13, tsc clean.
  Notable adaptations, judged acceptable before review:
    - wait-serial placed in serial order, not appended last (wokwi-cli treats wait-serial as a
      pause point; an appended step could never match an early boot line).
    - uploadFirmware never existed in client.ts; the upload was inline in Settings.tsx.
    - shared/types.ts carried no OTA reference, so it is untouched.
  Concerns carried to review: stale OTA references left in docs/codebase/*.md and
  docs/TESTING.md Tier 3 (an instruction to test a deleted endpoint), and only T01 re-run.
Task 1: review dispatched (ses_dc3a12e7fffeKMw0gI9dehi8Am, model opencode-go/kimi-k3.1-pro,
  package review-850b1d2..3f894f4.diff).
Ruling (operational, from Task 1 report): a device already flashed keeps the old upload form
  in LittleFS until `pio run -t uploadfs`; taking this firmware requires USB access to the
  board first, because after this commit no network flash path exists. Recorded for the
  Task 27 operator runbook — it is not a code finding.

Task 1: review = Needs fixes (6 Important, 0 Critical; reviewer kimi-k3.1-pro).
  Good per reviewer: deletion thorough, signatures preserved, no actuator/safety change,
  T01 RED/GREEN valid, flash down to 83.0%, USB-only documented.
  Findings: (1) bare `pio run -t upload` builds BOTH envs (no default_envs) -> wrong image risk;
  (2) unmatched /api/* returns with no response (hang) instead of 404; (3) docs/codebase/* and
  docs/TESTING.md Tier 3 still advertise/test the deleted endpoint; (4) runner forbids only the
  literal ArduinoOTA, so the old "write API + OTA" string would pass; (5) full verification set
  not run (only T01); (6) minor: unclassified noise in evidence.
Task 1: Ruling: shared/types.ts listing was a plan defect, not implementer error — the file has
  no OTA type. Do not force an edit. Cost if wrong: none, Task 24 adds field-level checking.
Task 1: Ruling: `WebSrv copy.cpp.backup` stays (Task 26 owns repo leftovers); the acceptance grep
  is amended to exclude it explicitly. Cost if wrong: a stale duplicate keeps advertising a dead
  route to anyone who greps the source tree — tracked in Task 26.
Task 1: fix round 1/5 dispatched (resume same implementer, findings file task-1-findings-1.md).

Task 1: fix round 1 (model opencode-go/glm-5.4 hit the 5-hour Go limit mid-round after
  committing nothing; controller finished the remaining doc edits, ruling below).
  Done by implementer before the limit: flash commands qualified -e esp32dev (DEPLOYMENT.md),
  WebSrv 404 for unknown /api/, run-tests.sh token ArduinoOTA -> OTA, wokwi README + T01 comments.
  Done by controller: docs/codebase/INTEGRATIONS.md (update mechanism + auth posture tables),
  STRUCTURE.md, ARCHITECTURE.md (loop order lost network.handleOTA()), STACK.md, CONCERNS.md
  (both OTA risks marked resolved), docs/TESTING.md Tier 3 (404 assertion + pending signed path).
  Skipped: finding 6 (annotate evidence noise) — cosmetic, evidence dir is not shipped.
Verification on the fixed tree, all locally run by the controller:
  make -C tests/host run -> 13 tests, 0 failed, 47 checks
  node tools/check-contract.js -> Contract OK: 21/15/21
  pio run -e esp32dev -> SUCCESS, Flash 83.0% (1305449/1572864)
  pio run -e wokwi -> SUCCESS
  cd webapp && npx tsc --noEmit -> exit 0
  bash tools/run-tests.sh -> T01 PASS, T02 PASS, T03 PASS, T06 PASS (4/4 with the OTA guard)
Ruling: the docs are an audit snapshot of the codebase; a line describing a removed risk is
  marked resolved rather than deleted, so the audit trail survives. Cost if wrong: a future
  reader sees "resolved" where history was wanted — cheap.
Task 1: fix committed d9a670e; re-review package generated (3f894f4..d9a670e).

## Infrastructure constraints (affect every later dispatch)

- `opencode-go/*` (the flat-rate subscription) hit its 5-hour usage limit mid Task 1.
- `opencode/*` non-free models are pay-as-you-go and the balance is empty (403 "Insufficient balance").
- Working models: `opencode/*-free` (mimo-v2.6-flash-free, nemotron-3.5-super-vl-free,
  seaglass-alpha-free, tidepool-alpha-free, hy4-flash-free, flint-40b-free, iceman-free)
  and, once the Go window resets, `opencode-go/*`.
- Consequence: implementers and reviewers run on free models. Expect shallower self-review;
  the controller reads every diff and re-runs the full verification set before recording
  a task as done. This is a deliberate compensation, not a relaxation of the gate.

## Ruling amending Task 2 (supersedes the ALLOW_EMPTY_TOKEN ruling in the plan scan)

The pre-flight scan proposed an `ALLOW_EMPTY_TOKEN=1` compile-flag escape so CI could build
without `secrets.h`. **Rejected:** an escape hatch on a fail-closed guard is exactly the kind of
thing that later gets baked into a release script. Replacement:
- the `#error` is absolute for `esp32dev` (no macro can silence it);
- `WOKWI_SIM` keeps the empty default and the loud `#warning` (the simulator has no secrets);
- CI and any clean checkout that must build `esp32dev` run `node tools/gen-secrets.js --ephemeral`
  first, which writes a throwaway `secrets.h` with random values, never a real one.
  **Reassigned to Task 26** (the CI task), not Task 2: Task 2 only had to make the build
  refuse. `--ephemeral` must refuse to overwrite an existing `secrets.h`.
- `.github/workflows/ci.yml` calls it before any `esp32dev` build.
Cost if wrong: a contributor cloning the repo cannot `pio run -e esp32dev` without one extra
command. That is the intended friction.

Task 1: review round 2 (mimo-v2.6-flash-free) = Needs fixes.
  Closed: findings 2 (404), 3 (docs rewritten), 4 (OTA token), 5 (verification recorded).
  Partially closed: 1 — DEPLOYMENT.md swept, but QUICK_START.md, README.md,
    tools/upload-filesystem.sh (all named in the finding) were never touched; also
    docs/codebase/STACK.md:61-62 and tools/build-and-deploy.js:100,102.
  Not closed: 6 (evidence legend) — I had skipped it; now written.
  Real regression from MY docs rewrite: INTEGRATIONS claimed "fail-closed when unset" and
  "constant-time compare". Both are Task 2 deliverables. At this commit isAuthorized()
  returns true on an empty token and the compare is String ==. Corrected to state the
  current fail-open behaviour and that Task 2 changes it.
  Also fixed minors: CONCERNS control-endpoint row said mitigation "none"; STRUCTURE LOC
  (308->324, 115->80); ARCHITECTURE named safety.feedWatchdog() (real call is
  esp_task_wdt_reset()) and cited main.cpp:118-195 for a loop at 153-228.
  Ruling: I made these edits directly instead of redispatching — the provider budget is
  exhausted and the edits are mechanical doc/string changes I can verify myself
  (node --check, bash -n, check-contract). A fresh reviewer still gates the result.
Task 1: commit 3594fee; final review round 3 dispatched (seaglass-alpha-free).

Task 1: review round 3 (seaglass-alpha-free) = Needs fixes, one item.
  Six of seven items closed; sweep verified complete by the reviewer ("every flash command
  carries -e esp32dev"); auth description judged truthful; tooling edits regression-free;
  evidence legend judged accurate and useful.
  Sole blocker: ARCHITECTURE.md cited main.cpp:153-228 for a loop that closes at 229.
  Also named in passing as out of scope but stale: ARCHITECTURE.md:64 still described the
  watchdog as the removed feedWatchdog()/isWatchdogExpired() pair, and STRUCTURE.md's
  main.cpp entry points/LOC were two revisions old.
Controller ruling: DONE. Those three were fixed in 6b39945 and verified by command
  (`wc -l firmware/src/main.cpp` = 229; `grep esp_task_wdt` finds the real init/add/reset;
  `grep feedWatchdog` finds no code symbol). A fourth review round would re-read three
  documentation lines whose correctness is now machine-checkable; the reviewer had already
  approved everything else. Cost if wrong: a doc line is off by one, caught by the next
  reader of that file.
TASK 1 COMPLETE. Commits: 3f894f4 (removal), d9a670e (404 + sweep + guard), 3594fee (full
  sweep + honest auth posture), 6b39945 (line ranges, watchdog intent).

## Ruling adding to Task 2 (Wokwi determinism)

`firmware/platformio.ini` [env:wokwi] overrides WIFI/MQTT but NOT API_TOKEN, so today the
Wokwi boot line "API token protection enabled" is only true on a machine that happens to have
`firmware/include/secrets.h`. A fresh clone or CI would print the UNPROTECTED warning and the
scenario's assumption would silently invert.

Ruling: [env:wokwi] gains a fixed 32+ char `-DAPI_TOKEN=\"wokwi-sim-token-0123456789abcdef\"`.
It is a simulator constant, not a secret. Consequences, all intended:
- the compile guard stays absolute for esp32dev (no escape macro);
- `isAuthorized()` can return false on an empty token in every build, with no special case;
- the T01 boot assertion is deterministic on any machine, CI included.
Cost if wrong: a reader might mistake the sim token for a credential. The name says wokwi-sim.

Model churn log: tidepool-alpha-free dispatch for Task 2 failed immediately
("Upstream request failed: Model is unavailable") without touching the tree; redispatched on
seaglass-alpha-free. free-tier availability is not stable, so every dispatch is followed by a
`git status` check before assuming the implementer ran at all.

Task 2: implementer DONE (fbd4c5d). Controller read the diff before review and fixed two
  defects the self-report did not catch:
  1. `sizeof(API_TOKEN) >= 32` accepts a 31-character token (sizeof counts the NUL). Changed to 33.
  2. the host suite read `API_TOKEN` through AuthToken.h's __has_include("secrets.h"), so it
     passed on this machine and would have run against an empty token on a clean checkout.
     Host Makefile now pins `-DAPI_TOKEN="host-test-token-0123456789abcdef"`.
  Verified with secrets.h moved aside: host 14/14 green, esp32dev fails with the #error,
  restored header sha256 identical (still the .env token).
  Ruling on the guard form: GCC cannot evaluate sizeof(string literal) in `#if`, so the
  implementer used `#error` for "undefined" plus `static_assert(sizeof>=33)` for "too short".
  Same guarantee, standard C++; accepted.
  Ruling on AuthToken.h pulling secrets.h: kept — Config.h includes <Arduino.h> and therefore
  cannot be included by the host build, and the Makefile now defines the token first, so the
  pull only matters for the firmware TU where Config.h already ran.
Task 2: commit e298d41; review dispatched.

Task 2: review round 1 (mimo-v2.6-flash-free): spec compliant on R1-R6; ONE Important.
  Important: eviction by oldest-last-failure discarded a LIVE counter, so 5 rotating source
    addresses reset each other and no IP ever reached 10 -> the lockout never fired. Reviewer
    noted the rule was mine (R5), not the implementer's deviation. Correct diagnosis.
  Minor: null peer key skips accounting; eviction min-comparison not wrap-safe; no lockout test;
    hermeticity rests on a Makefile flag; 429 log can flood; RAM-only state resets on reboot.
Controller ruling: extracted the policy into `firmware/include/AuthLockout.h` (dependency-free,
  host-testable), corrected the rule (only an EXPIRED slot is ever reused; a saturated table
  refuses the attempt with 429), made the window comparison signed-delta wrap-safe, and added
  three tests including the 5-address rotation that the old rule fails.
  Decided against a global failure budget: saturation already bounds unaccounted attempts to
  zero, and a global counter would let one noisy device lock out the operator's phone.
  Null peer key stays unkeyed (token check still gates; ESPAsyncWebServer always sets client()).
  RAM-only state accepted: a reboot already drops the request queue, and USB reflash is the
  documented recovery; a brute-forcer cannot reboot the device without the token.
  Verification: host 17 tests / 78 checks, esp32dev + wokwi SUCCESS, contract 21/15/21, T01 PASS.
Task 2: commit 9119f27; re-review dispatched (same reviewer model for continuity).

Task 2: re-review = Approved. Reviewer walked the 5-IP state machine and confirmed every
  attempt beyond 4x10 counted failures is refused with a byte-identical 429 without token
  evaluation, so there is no oracle and no unaccounted guess. It also confirmed the new test
  genuinely fails against the old rule.
  Four Minors applied in 646830f (all proposed by the reviewer, none invented):
    1. signed delta made an entry untouched >24.9 days read as live -> unsigned delta.
    2. kIpLen 16 truncated IPv6 keys -> 40.
    3. the boot warning said the API was UNPROTECTED when it now rejects every write.
    4. recordFailure's "call check() first" precondition is now stated.
  Not applied: hash keys instead of widening (40 bytes is exact and simpler); 429 log throttle
  (same pattern as the existing 401 log); RAM-only state (a reboot needs physical access).
  Ledger drift fixed: `gen-secrets.js --ephemeral` reassigned to Task 26.
  CI comment corrected: it still promised Config.h placeholders that now stop esp32dev.
TASK 2 COMPLETE. Commits: fbd4c5d, e298d41, 9119f27, 646830f. Host 17/78, both envs SUCCESS.

Task 3: implementer DONE (e34f0b4). Controller fixed one regression before review:
  `readPidVersion` sent `ver` through readNumber() -> float32. PID versions are Date.now()
  ms epochs (~1.7e12) compared by ControlLogic as `version < lastAppliedVersion`; float32
  steps by 131072 at that magnitude, so neighbouring versions collapse and a stale PID
  update is accepted as current. Added `readVersion()` (integers only; rejects bool, string,
  fraction, negative) and made a present-but-invalid `ver` drop the whole update instead of
  applying it with version 0 (which would disable the check entirely). 7af9130.
  Also: ArduinoJson v6.21 (firmware) needs `doc.as<JsonObjectConst>()` where the host's
  bundled version coerces implicitly — the host suite compiled while the firmware did not.
  Ruling on the plan's enum: SET_HEATER/SET_HUMIDIFIER/OTA_REQUEST omitted, recorded.
  Verification: host 29 tests / 206 checks, both envs SUCCESS, contract OK, T02 PASS, tsc OK.
Task 3: review dispatched.

Task 3: review = Approved, no Critical, no Important. Four Minors; three applied (precedence
  comment, lambda comment, report count 28->29), one accepted as-is (a 2048-byte pool can fail
  NoMemory on a pathological payload, which drops the message — fail closed, unchanged from
  before this task). TASK 3 COMPLETE.

Task 4: controller implemented (f013366). Defect: the onSyncRequired lambda declared
  `float t, h;` then called the RATE-LIMITED readSensor(), which returns without writing
  the caller's variables -> arbitrary stack contents published as the chamber temperature
  on a RETAINED topic (served to every future subscriber). Fix: header-only
  telemetryIsPublishable(healthy, t, h) + both publish sites read the cache.
  RULING (plan deviation): tests/wokwi/T04_no_uninitialized_status.yaml is impossible.
  publishStatus() returns early when the broker is not connected and [env:wokwi] sets
  MQTT_BROKER_PORT=1, so no simulated run ever reaches a status publish. A wait-serial on
  that line could never fail = theatre. Replaced by a host test; plan Task 4 rewritten.
  broadcastUpdate(float,float) confirmed inert (frame comes from api->getStatusJson).
  Verification: host 30/214, both envs SUCCESS, contract OK, T01 PASS, T02 PASS (one
  transport 1006 then PASS), tsc clean.
Task 4: review dispatched.

Task 5: controller implemented (c3e5bf9). .gitleaks.toml with 3 rules (credential
  #define, credential -D flag, HiveMQ tenant host) + justified path allowlist; CI job
  downloads gitleaks 8.28.0 pinned and runs `gitleaks dir` (tree, NOT history).
  RULING: tree-only scan. `Elena290703` is still in 10+ commits and their PR diffs, so a
  history scan fails forever and can only be "fixed" by rewriting published history, which
  unpublishes nothing. Rotation is the remedy (blocked on user). DEPLOYMENT.md now states
  rotate-before-review-or-merge.
  Doc drift fixed (Task 2 made these false): "Config.h keeps REPLACE_ME placeholders so a
  clean checkout compiles" (it #errors) and "an empty API_TOKEN disables the check" (it
  rejects every write). Same in .env.example.
  Verification: gitleaks clean (0 findings), rule fires on a scratch #define (exit 1) and
  clears after deletion, contract OK, host 30/214.
  Concern recorded: webapp/src/components/ConnectionSettings.tsx hardcodes the tenant host.
Task 5: review dispatched.

Task 4: review = Approved, no Critical. Three Important findings, all real and applied (ac33080):
  I1 `isSensorHealthy()` is COMPUTED, not a latch (lastSuccessfulRead!=0 && errors<5 &&
     now-last<=10s). My report said "cleared by a failed read" - wrong; corrected. Also
     refreshHealthCheck() forged lastSuccessfulRead without a read; it now only clears the
     read rate-limiter.
  I2 periodic publish used currentTemperature while gating on hardware.isSensorHealthy().
     begin()'s test read fills the cache but not main's locals, and readSensor() bypasses
     its rate limiter only on the FIRST call - so at boot the gate could be true while
     currentTemperature was 0.0, and CONTROL would heat on the placeholder. setup() now
     seeds the locals from the boot reading; publish reads the cache.
  I3 availability "online" rode on publishStatus, so gating status withheld the heartbeat
     and left the retained LWT "offline" on a live device. Moved to reconnect().
  Minors applied: broadcastUpdate args annotated; -0.0 and large-finite cases pinned.
  Host 30/216, both envs SUCCESS, T01+T02 PASS, tsc OK.

Task 5: review = Needs fixes. Two Important, both applied (9a42a2e):
  I1 `needs:` was missing: file order does not order Actions jobs. webapp+firmware now
     need the secrets job.
  I2 only #define/-D shapes were caught. Empirically confirmed the reviewer's claim: a
     value pasted as NAME=..., NAME: "..." or {"NAME": "..."} was invisible. Two rules
     added (quoted + dotenv), verified against scratch files: md/sh/json/backtick all fire,
     `env.API_TOKEN = crypto.randomBytes(16)` does not.
  Minors applied: curl -f, sha256 verification of the pinned asset, platformio.ini scanned
  again (token exempted by value), stale CI comment removed.
  Not fixed: an escaped quote inside the value (`"pa\"ssword"`) and secrets named something
  other than the three keys; both recorded in the report.
Task 4+5: combined follow-up re-review dispatched.

Task 4+5: follow-up re-review. All five findings closed, no new defect from the diff.
  It surfaced one PRE-EXISTING hole that undercut the guarantee: readSensor() ignored
  getEvent()'s bool and read two uninitialized events. On an I2C/CRC error the old code
  validated stack garbage; an in-range value cleared sensorErrorCount, re-armed
  lastSuccessfulRead and reached control.update(). Fixed in 545779b (zero the events,
  treat false as a failed read). Both envs SUCCESS, T01+T02 PASS.
  Q5 "literal x not caught": declined. The floor is 8 characters; a 1-char value is not a
  credential, and lowering the floor would flag `API_TOKEN=` in prose. The reviewer's
  realistic 19-char values are caught by the right rules.
TASK 4 COMPLETE (f013366, ac33080, 545779b). TASK 5 COMPLETE (c3e5bf9, 9a42a2e).
Task 6 brief written with rulings; dispatched next.

BLOCKED: Wokwi free monthly CI-minute quota exhausted (2026-12-03, "You have used up your
  Free plan monthly CI minute quota"). No scenario run is possible until the window resets.
  Consequence: the quick suite (T01/T02/T03/T06) is no longer an available gate for the
  remaining tasks; verification is now host tests + both pio builds + contract + tsc, and
  the Wokwi tier must be re-run after the reset before any flash.

Task 6: complete (4acd313, executed inline after the user cancelled subagent dispatch).
  tick() self-throttles to SAFETY_INTERVAL_MS and returns the last verdict when skipped;
  checkSafety() is a wrapper. errorCount is uint32_t and counts rising-edge EVENTS.
  Per-class LogState members replace the function-local static (first occurrence logs,
  then 60 s). consecutiveSensorFaults latches after SENSOR_ERROR_THRESHOLD evaluations and
  main now passes the real health flag, so that branch is live. heaterActive/humidifierActive
  replace the startTime sentinels. Rollover tests included.
  Controller read the whole diff (SafetyManager.cpp/h, Config.h, main.cpp are gate files).
  Evidence: host 30 tests / 230 checks, esp32dev + wokwi SUCCESS, contract OK. T02 log-size
  check NOT run: quota. Log bounding is proven by the host tests instead.
  Ruling: Wokwi verification deferred to after the quota window resets; recorded above.

Task 7: complete inline (105052f). HumidityTypes default members; HumidityControl ctor +
  loader branches; MqttManager drift baselines seeded in begin() (_lastHKp/_lastHKi were
  NEVER initialized); ControlLogic loader names its outcome and stops counting an absent
  namespace as a CRC error.
  Ruling: `Preferences::begin(ns,true)` cannot distinguish "empty" from "unavailable", so
  that one branch says both — cost if wrong: a slightly wordier log line.
  Two characterization tests inverted deliberately (the silence WAS the defect).
  Evidence: host 31/238, both envs SUCCESS, contract OK, tsc OK, gitleaks 0. Wokwi not run.
  Gate files touched: ControlLogic.cpp, HumidityControl.cpp.

== Inline execution (user directive 2026-12-03): no subagents, session model, faster. ==
Task 6  complete 4acd313   (subagent landed it; controller reviewed + fixed the boot hazard)
Task 7  complete 105052f   host 31/238
Task 8  complete a75715c   host 34/263
Task 9  complete 85d3dd7   host 37/290; TFT screenshot deferred to Tier 2
Task 10 complete 6f6472c   host 41/305
Task 11 complete 34f695f   host 47/328; ControlLogic+HumidityControl+SafetyManager+Config gate
Task 12 complete 5324dbc   host 52/350; release 1 223 893 B (77.8%), no repartition
Task 13 complete 3e0f8d5   host 38/296
Task 14 complete 5592285   host 55/439; race itself = Tier 3 soak (documented)
Task 15 complete 40c9f6b   host 56/453; WS gate on data, not handshake (library has no hook)
Task 16 complete d0208c3   host 59/532
Task 17 complete c9c1b1a   host 60/554
Task 18 complete 0a5d60c   host 63/566; preset path not host-testable (WiFi.h)
Task 19+20 complete 8d04504 host 71/596; golden image 281 B, digest 783e76e1..
Task 21 complete 905c024   host 76/634
Task 22 complete 04d4fe8   host 85/670; install path = Tier 3
Task 23 partial e74b587    two-role ACL proof needs the HiveMQ console
Task 24 complete b3a37c8   field-level contract check; 11 drifts resolved
Task 26 complete 034e8ce   AGENTS.md committed; code timebombs removed

Ruling: Task 25 delivered the lying-behaviour fixes only (publish()->bool, PID ver trap,
  ranges.ts, client error surfacing, WS auth, status field alignment). Still open and NOT
  silently claimed done: broker credentials in localStorage, detectTransportMode() pinned at
  boot, one freshness-tracked status store + "dati vecchi di Ns" badge, MqttContext
  cleanup/backoff, a11y pass, Playwright specs.
Ruling: the release signing key is NOT generated here. An agent-generated trust root in the
  repo is worse than none; docs/DEPLOYMENT.md carries the one-time human procedure, and with
  no key compiled in every manifest is refused (fail closed).

Final review: self-review (no subagent tool, per the user's directive).
  Two findings, both fixed with a test that failed first:
    - the re-arm gate sat above ControlLogic's bookkeeping, so a disarmed chamber lost
      setpoints on reboot and never expired its program (522bf03, disarmed_chamber_still_persists_and_expires RED 3 -> GREEN)
    - the update journal was loaded after mqtt.begin(), so the first retained update/status
      announced idle (same commit)
  Accepted/declined:
    - Q: bucket-window off-by-one and median-ring fill bug -> both already fixed in-tree
    - declined: vendoring a WS handshake hook into ESPAsyncWebServer (library fork, scope)
    - declined: lowering the gitleaks value floor below 8 chars (would flag API_TOKEN= prose)
Deferred minors (final):
  - APIHandler has no host harness (WiFi.h), so preset-store capacity/uniqueness is proven by reading + live tier only
  - ControlLogic still carries now-unused pidLastError/pidLastTime; LoopController owns the timing
  - T06/T07/T09 scenarios written but never executed (Wokwi free quota exhausted 2026-12-03)
  - identity provisioning has no authenticated endpoint yet (setDeviceId exists, unreferenced by HTTP)
  - UpdatePanel has no cancel: the lease expiry is the cancel; the plan asked for an explicit one

Ruling (user decision 2026-12-04): Task 25 is SUSPENDED, not completed. Landed before the
  suspension: publish() -> boolean, the device-PID ver=0 echo trap, ranges.ts as the single
  copy of the four setpoint bounds, client.ts surfacing device rejection messages, WS
  auth-on-data, and the status-field alignment Task 24 demanded. Still open and explicitly
  not counted as done: broker credentials in localStorage, detectTransportMode() fixed at
  boot, one freshness-tracked status store with a "dati vecchi di Ns" badge, MqttContext
  cleanup + WS backoff, the accessibility pass, and Playwright specs. The PR body states this
  so "26/27 done" is not read as "the webapp tells the truth".

Landing 2026-12-04: branch pushed, PR #4 open, PR #3 closed with a link.
  CI caught two things my local builds hid, both now fixed and disclosed in the PR body:
    1. `NetworkManager` collides with a global class of the same name in the
       arduino-esp32 core (libraries/Network/src/NetworkManager.h) under the same include
       guard. Local core 4.2 did not expose it; the runner's core 3.3 failed with
       "redefinition" and then "no member named getRSSI". Renamed to NetworkLink.
    2. `platform = espressif32` was unpinned: CI resolved 9.0.0, my machine 7.1.3 — two
       different compilers behind every flash number in this branch. Pinned 7.1.3.
  Also: my CI steps assumed repo root inside a job whose working-directory is firmware/,
  and gen-secrets --ephemeral demanded a .env that a clean checkout must not have.
  Final CI on the PR head: Secrets ✓, Firmware ✓ (wokwi + self-test + esp32dev + size gate),
  Webapp ✓.

== Follow-up (2026-12-04, outside the 27-task plan): making the device operable remotely ==
Ruling: the field incident (a board that could not join anything) came from `.env` lines
  copied out of Config.h WITH their quotes and `// Change this` comment. gen-secrets.js
  accepted them and emitted `#define WIFI_SSID "\"DOMOTICA\" // Change this"`. Fixed three
  ways: the parser strips inline comments and unquotes properly; cString REFUSES a value
  containing a quote or backslash instead of escaping it; shape validation rejects bad SSID/
  password/broker/device-id before writing anything. Pinned by `--self-test` (in CI) with the
  exact broken line as a fixture, and by the RuntimeConfig charset rule that refuses quotes.
Task F1 complete: RuntimeConfig (NVS `net_cfg`: ssid, wifiPassword, broker, port, mqttUser,
  mqttPassword, deviceId, CRC32) with compiled defaults as fallback. NetworkLink, MqttManager,
  APIHandler and FirmwareUpdateManager read it instead of the macros; DeviceIdentity deleted
  (one store, not two). `GET /api/config` returns booleans for the secrets, never the values.
Task F2 complete: recovery provisioning. `CHAMBER-SETUP-<last4>` AP (passphrase = API_TOKEN,
  refused if the token is empty) after SETUP_AP_AFTER_MS of failed association or when no SSID
  exists; firmware-served portal at /setup; the AP closes itself when the network returns.
  The portal is compiled into the firmware rather than shipped in the LittleFS bundle, because
  it has to work when there is no network and the stored UI is stale.
Task F3 complete: remote re-arm on chamber/<id>/rearm/request, requiring {"confirm":true},
  acked on /rearm/ack with pending_rearm, logged. Without this every power cut needed a person
  in front of the display, which is what the anti-goal forces.
Task F4 complete: release key pair generated (`node tools/init-signing.js`, idempotent, never
  regenerates), public half committed as keys/release.pub.pem + ReleasePublicKeyData.h
  (178-byte SPKI P-256, asserted by a host test and cross-checked by check-contract.js).
  Private key is mode 0600, git-ignored, allowlisted in .gitleaks.toml by path.
  STILL HUMAN: copy it into the `firmware-release` environment secret + required reviewer.
Evidence: 92 host tests / 747 checks, esp32dev SUCCESS (1 282 401 B / 81,5 %), wokwi SUCCESS,
  contract 24 paths + 17 topics, gitleaks exit 0. Wokwi scenarios still blocked by quota.
Consequence worth stating: NVS survives an app update, so a CI-built binary that carries no
  real credentials is now safe to install on a provisioned device. Before this change it would
  have destroyed the device's network settings.

Task F3b complete: the dashboard's Riattiva button works in cloud mode too. It called only
  the device's HTTP endpoint, which is LAN-only by design, so from the Vercel page the banner
  appeared and the button could not do anything. Now: device-hosted -> POST /api/rearm,
  remote -> {"confirm":true} on chamber/<id>/rearm/request with the result read back from
  /rearm/ack. 92 host tests / 747 checks, webapp build clean.

Follow-up (2026-12-04, pre-flash): the GitHub update path was broken three ways at once.
  UPDATE_MANIFEST_URL carried the literal REPLACE-ME owner; root_ca trusted only ISRG Root X1
  while github.com chains to Sectigo E46 (objects.githubusercontent.com closes only via the
  YR->X1 cross-sign); the release workflow published manifest.json but devices fetch
  manifest-<deviceId>.json. All three fixed and live-verified (openssl chains pulled tonight).
  Also established: the repo is PRIVATE, and device downloads carry no credential -> the repo
  must go public (after HiveMQ rotation) or remote updates can never work. No remote reboot
  endpoint exists: a power cycle is required after POST /api/config for broker credentials.

Follow-up (2026-12-04): broker migration HiveMQ Cloud -> EMQX Cloud serverless
  (o18a6127.aka.eu-central-1.emqxsl.com), driven by the user's infrastructure change, before
  any board was flashed with the new code. Chain verified live: leaf <- Encryption Everywhere
  DV G2 <- DigiCert Global Root G2, so the CA bundle grew DigiCert G2 (today's anchor) plus
  G4 and both G5 roots (rollover insurance; free in a bundle). The webapp hardcoded HiveMQ's
  8884 WSS port in two places and auto-restored it from localStorage - a browser left pointed
  at a dead broker silently. Now: webapp/src/api/mqttEndpoint.ts is the single host constant,
  MqttContext builds wss://host:8084/mqtt (EMQX standard secure listener), and a saved config
  for any other host is dropped instead of restored. DEPLOYMENT.md rotation order, transport
  table and ACL section rewritten for EMQX. HiveMQ itself is abandoned, which retires the
  leaked Elena credential without a rotation step. 92/747, esp32dev 82,2%, wokwi OK, gitleaks 0.

Follow-up (2026-12-05, USB flash on real hardware - first time this firmware ran on silicon):
  Board flashed via usbipd+CH340 (esp32dev, uploadfs then upload). Two real defects only the
  hardware exposed:

  1. OTA-slot confusion: the flashed app (ota_0) was correct but the board booted a stale app
     until otadata was cleared (boot_app0 not re-routed by the plain app upload). Erasing the
     otadata region (0xD000/0xE000) let the bootloader fall back to ota_0; version then read
     1.0.5 over HTTP and the MQTT path appeared.

  2. MQTT callback double-parse (THE silent one, no hardware needed but no test caught it):
     MqttManager::callback parsed the payload, then /rearm and /update branches re-parsed the
     SAME char buffer. ArduinoJson parses non-const char* IN PLACE and rewrites it, so every
     re-parse returned InvalidInput. Remote re-arm - the entire reason the chamber needs no
     finger on the display after a blackout - did nothing while logging "payload non valido".
     Fix: parse through a const pointer (copies strings, buffer stays pristine), arena doubled
     to pay for the copies. Pinned by a host test asserting both the trap and the fix
     (93 tests / 753 checks). After the fix + reflash: rearm/ack {applied:true,
     pending_rearm:false} and it holds across subsequent status frames, heater stays off at
     setpoint 0. Board confirmed on EMQX at 192.168.1.49, fw 1.0.5.

  CA bundle corrected for EMQX: DigiCert Global Root G2 is what the broker chains to (leaf <-
  Encryption Everywhere DV G2 <- G2), not ISRG/Sectigo. The 9-cert bundle failed EMQX TLS
  outright (mbedTLS stops at the first unparseable cert, dropping needed roots); reduced to 6,
  ordered DigiCert-first so a GitHub CA issue can never silence the broker. Live-verified
  chain on the endpoint. esp32dev+wokwi SUCCESS, gitleaks 0, pushed, CI green.

Follow-up (2026-12-05 evening, hardware TLS session): GitHub-release OTA is BLOCKED on
  core 2.x, not by our code. Chain of evidence: suspendTls freed 105KB and EMQX+github.com
  both verified; the redirect target release-assets.githubusercontent.com (LE Generation Y:
  leaf <- YR1 <- RootYR-cross-by-X1) failed X509; byte-pinning the cross broke the shared
  bundle (6 roots => EMQX alloc failure => chamber offline); stock mbedtls-2.28.8 built on
  this PC verifies the same chain with X1 alone. Conclusion: the forked mbedTLS/RSA-4096-MPI
  path cannot complete GenY chains. Bundle restored to the 2 DigiCert roots the broker needs;
  chamber re-verified online (1.0.5, re-arm ack applied). DEPLOYMENT.md gained a
  "Known limitation" section with the two exit paths (mbedtls-3.x core, or boring-chain host).
  Also fixed tonight: missing network.update() call in loop (recovery AP / NTP re-arm were
  dead code), FAILED-without-lease-release (30-min retry lockout), redirect following, WDT
  feed in the image pump, 16KB loop stack, reset-reason boot print, NoMemory JSON arenas.
