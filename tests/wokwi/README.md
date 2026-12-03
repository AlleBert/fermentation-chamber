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
- **Le autotune non sono innescabili da scenario.** Il profilo `fast` definisce
  `TEST_START_HUM_AUTOTUNE`, letto in `main.cpp` sotto `#ifdef`: mai definito in
  un build di produzione.
- **Il profilo `fast` comprime solo i tempi**, non le leggi: i `HUM_AT_*` di
  `Config.h` passano da 120/30/300 s a 5/3/8 s. Senza, quel caso costa 7,5 minuti
  di quota.
- **NVS non sopravvive tra run**: il round-trip `scrivi → riavvia → leggi` per
  `pid_params`/`hum_params` e' Tier 2 (board reale). Qui si verifica solo il
  ramo a NVS vuota.

## Casi

| ID | Profilo | Programma | Verifica |
|---|---|---|---|
| T01 | plain | assente | boot completo, NVS vuota, `API token protection enabled`, `Update path: usb-only (no LAN ota)` (il runner vieta inoltre `OTA` maiuscolo nel log), watchdog armato, e **GPIO26/25 LOW con camera a 8 °C e 20 % RH**: nessun attuatore senza comando |
| T02 | plain | attivo | richiesta attiva sotto setpoint; **sotto `TEMP_SAFETY_MIN` si scalda ancora**; lettura implausibile (130 °C) → fail-safe entro `SENSOR_HEALTH_TIMEOUT` senza latch; 46 °C → latch di emergenza e attuatori spenti |
| T03 | plain | scaduto | `remaining: 0` → nessun ripristino, attuatori spenti (asserito anche come `--fail-text` dal runner) |
| T06 | fast | attivo | autotune umidita' arriva a COMMIT salvando **Kp=5.00 Ki=0.10**, cioe' i default di `Config.h` |

## Test di caratterizzazione

**T06 passa oggi perche' assere il difetto, non il comportamento voluto.** Il log
mostra che l'autotune impegna 5+3+8 s di stato `STEP_ON`/`OBSERVE`, poi scrive i
guadagni senza aver mai stimato nulla (`_atData` non viene popolato,
`_results.Kp/Ki` non vengono assegnati). Quando B1 verra' corretto, T06 va
riscritto per attendere valori **diversi** dai default e un `HumPIModel` popolato.

Le altre evidenze raccolte (A1 deadband termica assente, A5/A6 duty della PWM
temporale, D1 guard runtime umidita', B3 autotune termica) richiedono il plant
model e il profilo `full`: non sono coperte da questa batteria.
