# Wokwi quick suite

Runner: `bash tools/run-tests.sh [T01|T02|T03|T06]` (default: everything).
Token: `WOKWI_CLI_TOKEN`, letto da `~/.config/wokwi/token`.

Ogni caso ricarica `firmware/include/test_overrides.h` (git-ignored) e
`firmware/data/active_program.json`, ricostruisce `env:wokwi` + immagine LittleFS
e lancia `wokwi-cli` headless. Log in `tests/wokwi/logs/` (git-ignored).

## Vincoli del livello, che spiegano il disegno

- **Headless non ha HTTP.** `[[net.forward]]` di `firmware/wokwi.toml` funziona
  solo col gateway di VS Code, quindi REST/WebSocket/auth restano al percorso
  `live` (`verify-wokwi.sh` step 5 + Playwright). Qui non si possono comandare i
  setpoint via API.
- **Il comando arriva dall'immagine LittleFS.** `active_program.json` seminato nel
  filesystem viene ripristinato da `ControlLogic::loadProgramState()`, che rimette
  `MODE_AUTO` e i setpoint. Un caso usa `remaining: 0` per verificare il contrario.
- **L'autotune umidita' non esiste.** Risponde `unsupported` e i suoi `HUM_AT_*`
  di `Config.h` sono stati rimossi insieme alla FSM che li leggeva; non c'e' piu'
  alcun hook di test (`TEST_START_HUM_AUTOTUNE` era definito solo in build di
  test, mai in produzione).
- **Il profilo `fast` e' ora un no-op.** Serviva solo a comprimere quelle fasi;
  preservato per non toccare la tabella CASES, genera un `test_overrides.h`
  vuoto.
- **NVS non sopravvive tra run**: il round-trip `scrivi → riavvia → leggi` per
  `pid_params`/`hum_params` e' Tier 2 (board reale). Qui si verifica solo il
  ramo a NVS vuota.

## Casi

| ID | Profilo | Programma | Verifica |
|---|---|---|---|
| T01 | plain | assente | boot completo, NVS vuota, `API token protection enabled`, `Update path: usb-only (no LAN ota)` (il runner vieta inoltre `OTA` maiuscolo nel log), watchdog armato, e **GPIO26/25 LOW con camera a 8 °C e 20 % RH**: nessun attuatore senza comando |
| T02 | plain | attivo | richiesta attiva sotto setpoint; **sotto `TEMP_SAFETY_MIN` si scalda ancora**; lettura implausibile (130 °C) → fail-safe entro `SENSOR_HEALTH_TIMEOUT` senza latch; 46 °C → latch di emergenza e attuatori spenti |
| T03 | plain | scaduto | `remaining: 0` → nessun ripristino, attuatori spenti (asserito anche come `--fail-text` dal runner) |
| T06 | plain | attivo | **nessun log `[HUM-AT]`**: la FSM finta e' cancellata, l'autotune umidita' risponde `unsupported` (il runner la vieta come `--fail-text`) |

## Test di caratterizzazione

**T06 era un test di caratterizzazione del difetto ed e' stato riscritto.** La FSM
impegnava 5+3+8 s di `STEP_ON`/`OBSERVE`, poneva `success = true` senza mai
popolare `_atData` e salvava i guadagni cosi' come erano (Kp=5.00, Ki=0.10 = i
default di `Config.h`): riferiva una taratura avvenuta quando nulla era stato
misurato. Ora `startAutotune()` rifiuta, gli stati `H_AT_*` e i `HUM_AT_*` non
esistono piu', e lo scenario asserisce l'assenza di quei log.

Lo scenario **non e' stato eseguito**: il free plan Wokwi ha esaurito i minuti CI
mensili il 2026-12-03. Va rieseguito alla ripresa della finestra (Tier 1).

Le altre evidenze raccolte (A1 deadband termica assente, A5/A6 duty della PWM
temporale, D1 guard runtime umidita', B3 autotune termica) richiedono il plant
model e il profilo `full`: non sono coperte da questa batteria.
