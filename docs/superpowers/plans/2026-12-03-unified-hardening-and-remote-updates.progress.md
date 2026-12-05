# Todo — unified hardening & remote updates

Piano: `2026-12-03-unified-hardening-and-remote-updates.md`
Esecuzione: **inline** dal Task 6 (scelta dell'utente: nessun subagent, modello della sessione). Review finale sul ramo a fine piano.

Stato 2026-12-04: **26/27 task chiusi**, PR #4 aperta e CI verde; 25 sospeso su decisione dell'utente; 27 bloccato su hardware/console/quota Wokwi. Push e PR in corso.

Ordinamento modificato dalle ruling del pre-flight: **13 prima di 11**, **25 prima di 23**.
8d04504 contiene i task 19+20 insieme (stesso sottomodulo). Stato: **26/27 task chiusi**, 27 bloccato su hardware/console.
Stati: `todo` · `doing` · `review` · `done` · `blocked(hardware)` · `parked`

| # | Task | Milestone | Stato | Commit | Review |
|---|---|---|---|---|---|
| 1 | Eliminati i percorsi OTA non autenticati | M0 | **done** | 3f894f4, d9a670e, 3594fee, 6b39945 | approvato (3 round) |
| 2 | Token mancante = build che fallisce | M0 | **done** | fbd4c5d, e298d41, 9119f27, 646830f | approvato + 4 minor chiusi |
| 3 | Payload MQTT malformati rifiutati | M0 | **done** | e34f0b4, 7af9130 | approvato |
| 4 | Mai pubblicare telemetria non inizializzata | M0 | **done** | f013366, ac33080, 545779b | approvato + 3 important + getEvent |
| 5 | Segreti fuori dal repo per sempre (gitleaks) | M0 | **done** | c3e5bf9, 9a42a2e | 2 important chiusi |
| 6 | Supervisor a 1 Hz, log throttled, contatore 32 bit | M1 | **done** | 4acd313 | host 30/230; wokwi BLOCCATO quota |
| 7 | Tutto ciò che esce sul filo è zero-inizializzato | M1 | **done** | 105052f | host 31/238; gate: ControlLogic, HumidityControl |
| 8 | Le rejection si vedono (setters → bool) | M1 | **done** | a75715c | host 34/263, gate: ControlLogic+HumidityControl |
| 9 | Il pannello mostra il latch e lo apre da TFT | M1 | **done** | 85d3dd7 | host 37/290; screenshot TFT rinviato a Tier 2 |
| 13 | Autotune umidità: dichiara "unsupported" | M2 | **done** | 3e0f8d5 | host 38/296; T06 NON eseguito (quota) |
| 10 | Stadio PWM temporale estratto | M2 | **done** | 6f6472c | host 41/305 |
| 11 | Un `LoopController`, due configurazioni | M2 | **done** | 34f695f | host 47/328; flash 84.5% |
| 11b | Chip plant a ciclo chiuso per Wokwi | M2 | **blocked(wokwi)** | | quota CI esaurita |
| 12 | Autotune termica che arriva a COMMIT + misura release | M2 | **done** | 5324dbc | host 52/350; release 77.8% flash |
| 14 | Gli handler non mutano dallo task async | M3 | **done** | 5592285 | host 55/439; race = Tier 3 |
| 15 | Retry MQTT limitati, WS autenticata, cache header | M3 | **done** | 40c9f6b | host 56/453; gate WS su dati, non handshake |
| 16 | Setpoint persistiti dietro riarmo esplicito | M4 | **done** | d0208c3 | host 59/532 |
| 17 | "0 = OFF" uguale su REST e MQTT | M4 | **done** | c9c1b1a | host 60/554 |
| 18 | Preset/program/FS senza perdite silenziose | M4 | **done** | (vedi git) | host 63/566; presets non host-testabili |
| 19 | Release firmate da CI | M5 | **done** | 8d04504* | chiave pubblica = passo umano |
| 20 | Manifest firmato validato senza I/O | M5 | **done** | 8d04504* | host: 7 test status |
| 21 | Journal dei tentativi con lease | M5 | **done** | 905c024 | host 5 test |
| 22 | Install e rollback sul device | M5 | **done**(hw) | 04d4fe8 | state machine host; download = Tier 3 |
| 25 | Bugie silenziose della webapp fissate | M6 | **suspended** | b3a37c8, 034e8ce, 522bf03 | decisione utente: il resto (store unico, freschezza, a11y, Playwright, storage credenziali) resta aperto |
| 23 | Richiedere l'aggiornamento dalla dashboard | M6 | **done**(parz.) | e74b587 | prova 2 ruoli = console HiveMQ |
| 24 | Deriva di campo catturata dal contract check | M6 | **done** | b3a37c8 | 11 derive risolte; fixture = gateway |
| 26 | Docs e avanzi di codice veritieri | M6 | **done** | 034e8ce | AGENTS.md committato |
| 27 | Bring-up hardware e atterraggio del ramo | M7 | blocked(hardware) | | runway: chiave, rotazione, Tier 1-3 |

## Note di esecuzione

- **Task 27 non è eseguibile da agenti**: richiede la scheda fisica, la console HiveMQ e il router. Viene consegnato come runbook con i campi risultato vuoti.
- **Gate di sicurezza invariato**: Config.h, SafetyManager.cpp, ControlLogic.cpp, LoopController.cpp e `shared/*` non si uniscono senza lettura umana del diff.
- Ogni task lascia la suite verde: `make -C tests/host run`, `node tools/check-contract.js`, `pio run -e esp32dev`, `pio run -e wokwi`, `gitleaks dir`.
- **Tier Wokwi bloccato** dal 2026-12-03: quota mensile CI del piano free esaurita. Da Rieseguire prima di qualsiasi flash.

## Follow-up operativo (2026-12-04, fuori piano)

| # | Lavoro | Stato | Commit |
|---|---|---|---|
| F1 | Parser `gen-secrets` anti-corruzione + self-test in CI | **done** | (vedi) |
| F2 | `RuntimeConfig` in NVS (`net_cfg`) + `GET/POST /api/config` | **done** | (vedi) |
| F3 | Portale di provisioning su access point di recupero (`/setup`) | **done** | (vedi) |
| F4 | Riarmo remoto via MQTT (`rearm/request`, `rearm/ack`) | **done** | (vedi) |
| F5 | Coppia di firma generata, chiave pubblica committata e verificata dal contract check | **done** | (vedi) |
| F6 | Chiave privata nel secret `firmware-release` + required reviewer | **da fare (umano)** | — |
| F7 | Provisioning della rete reale di casa sua (dopo il flash) | **da fare** | — |
| F8 | Ruotazione credenziali HiveMQ | **da fare, dopo F7** | — |

Host 92 test / 747 check; esp32dev release 1 282 401 B (81,5 %); Tier 1 Wokwi ancora bloccato dalla quota.
