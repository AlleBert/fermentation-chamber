# Piano di hardening — Fermentation Chamber

- Data: 2026-10-18
- Base: `d2c5be8` (`main`) · worktree di lavoro: `/home/alle/.local/share/opencode/worktree/6fa75f/sync-functional-test`
- Nota: questo file è **staging** in `/home/alle/.opencode/plan` (plan mode). In implementazione va spostato in `docs/superpowers/plans/` secondo la convenzione del repo.
- Doc di contesto (staging): `/home/alle/.opencode/plan/codebase/*.md` → da copiare in `docs/codebase/` al primo step di implementazione.

---

## 1. Obiettivo

Rendere il sistema utilizzabile e sicuro per il caso reale: **cella di lievitazione** con resistenza 230 V (SSR) e umidificatore, comandabile **in locale** (TFT + telefono in LAN) e **da remoto via 4G** (comando, non solo monitoraggio), senza i difetti funzionali e di sicurezza rilevati.

## 2. Vincoli dichiarati dall'utente

| # | Vincolo | Implicazione |
|---|---|---|
| R3 | ESP32 raggiungibile **solo da LAN** (nessun port forwarding) | nessuna UI remota diretta verso il device; il remoto passa da un broker/relay |
| R5 | Webapp pubblicata su **Vercel** (sempre HTTPS) | cross-origin + mixed content verso il device; CORS sul device necessario ma non sufficiente |
| R5 | **Nessuna infrastruttura sempre-attiva** garantita (Tailscale/VPN) | si scarta l'opzione VPN |
| R2 | Anti-goal locali: mai attuatori ON senza comando esplicito; mai OTA non autenticata; mai comando dall'esterno della LAN | autenticazione obbligatoria su scritture e OTA; stato attuatori OFF all'avvio; nessuna apertura verso Internet |
| R6 | **Tutti** i lavori vanno fatti | nessuna voce P0-P4 è opzionale |
| AGENTS.md | Un umano deve leggere il diff prima del merge per `Config.h`, `SafetyManager.cpp`, `ControlLogic.cpp`, contratto `shared/` | queste modifiche richiedono revisione umana esplicita |

## 3. Decisione architetturale (con evidenze)

**Si mantiene l'architettura attuale.** Arduino/PlatformIO su ESP32 classico è adeguato a un device singolo con TFT_eSPI + Adafruit + AsyncWebServer; ESP-IDF non è giustificato. Ciò che si cambia è il **layer di trasporto** e la **postura di sicurezza**.

- **Un solo state store, due trasporti intercambiabili**, scelti da *dove è servita l'app*:
  - UI servita dal device (`http://<ip-esp32>/`) → **REST + WS** (same-origin, nessun CORS, works su iOS).
  - UI servita da Vercel → **MQTT over WSS**:8884 (unico percorso che funziona da 4G senza port forwarding).
- **Nessun gate davanti alla dashboard**: la modalità è determinata dall'origine, non da "MQTT configurato".
- **Remoto autenticato**: le credenziali del broker **fuori dal browser**; comando via funzione serverless Vercel che custodisce le credenziali lato server (infrastruttura che l'utente ha già, nessun processo sempre attivo).
- **Verifica CORS/locale**: la pagina Vercel non è autorizzata a comandare la LAN finché un test su Safari iOS reale non lo prova. Default: no CORS sul device.

Evidenze che sostengono la decisione:
- Pagina HTTPS → device HTTP: senza `Access-Control-Allow-Origin` il `fetch` è bloccato (CORS); con `ACAO: *` risponde 200. WS apre solo con handshake `101` valido. (prova Playwright chromium-1248, 2026-10-18)
- Mixed content non bloccante su chromium-1248; **non verificato su WebKit/iOS** → rischio aperto.
- Il device è LAN-only (R3) e le API non hanno autenticazione (nessun `authenticate`/`Authorization` in `firmware/src`).

## 4. Lavori

### P0 — Sicurezza (bloccante)

| ID | Lavoro | File | Done |
|---|---|---|---|
| S1 | Ruotare WiFi + credenziali HiveMQ (già in git/PR merged → compromesse) e spostarle fuori dal repo in `firmware/include/secrets.h` (gitignored) con `secrets.h.example`; `Config.h` include `secrets.h` | `firmware/include/Config.h:12-47`, `firmware/.gitignore` | nessun segreto in file tracciati; build ok con `secrets.h` presente, errore chiaro se assente |
| S2 | Autenticazione su **tutte** le scritture API e su `/api/ota` (token o basic auth); l'OTA rifiuta update senza token | `firmware/src/WebSrv.cpp:200-270`, `firmware/include/APIHandler.h` | richiesta senza credenziali → 401; con credenziali → comportamento attuale |
| S3 | Decisione CORS esplicita: **nessun** header CORS (default sicuro); riattivabile solo dopo test iOS e solo per l'origine Vercel | `firmware/src/WebSrv.cpp` | assenza di CORS documentata in `docs/API.md` |
| S4 | Credenziali broker fuori dal browser: funzione Vercel come gateway autenticato (login utente + subscribe telemetria + publish comandi) | `webapp/src/**`, nuovo `api/` Vercel | il bundle non contiene credenziali; `localStorage.mqtt_config` non contiene password |
| S5 | Verificare se il client MQTT del device valida il certificato del broker (TLS) | `firmware/src/MqttManager.cpp` | esito documentato; se non valida, aggiungere CA/`setCACert` |

### P1 — Sync e trasporto (REST/WS-first)

| ID | Lavoro | File | Done |
|---|---|---|---|
| T1 | Firmware: incapsulare il frame WS come `{type:"update",data:{…}}` (il contratto lo già dichiara) | `firmware/src/WebSrv.cpp:307-309` | frame conforme a `shared/api-contract.json:122-159` |
| T2 | Webapp: riabilitare `useWebSocket` (ora commentato), riconnessione, un solo store, `fetchStatus` come fallback | `webapp/src/App.tsx:10,34,147`, `webapp/src/api/websocket.ts` | push live visibile; riconnessione dopo drop |
| T3 | Rimuovere il gate MQTT: modalità = origine dell'app, non `isConfigured` | `webapp/src/App.tsx:152` | aprendo l'UI dal device si vede la dashboard, senza login |
| T4 | Instradare i comandi sul trasporto attivo (REST in locale, MQTT in remoto) | `webapp/src/components/Dashboard.tsx:119` e tutti i punti di scrittura | setpoint/mode/preset funzionano in locale |
| T5 | Contratto a fonte unica: codegen o test di deriva sui 3 file `shared/` + `client.ts` | `shared/*`, `webapp/src/api/client.ts` | una modifica al contratto fa fallire la build se le copie divergono |

### P2 — Safety e controllo

| ID | Lavoro | File | Done |
|---|---|---|---|
| F1 | Watchdog reale: `esp_task_wdt` (o alimentazione solo da task critici); oggi `feedWatchdog()` è chiamato incondizionatamente a ogni `loop()` → non può mai scattare | `firmware/src/main.cpp:120`, `firmware/src/SafetyManager.cpp:147,173-175` | un blocco artificiale provoca reset; README dice il vero |
| F2 | Sotto `TEMP_SAFETY_MIN`: warning, **non** blocco del riscaldamento; separare i contatori d'errore per classe | `firmware/src/SafetyManager.cpp:57-93`, `Config.h:117-118` | cella fredda scalda; test documentato |
| F3 | Stato iniziale: sentinella "nessuna lettura" invece di `currentTemperature = 0.0f`; attuatori OFF prima di `hardware.begin()` | `firmware/src/main.cpp:31,37-59` | nessun warning fantasma; nessun blocco 5 s; SSR off al boot |
| F4 | Esporre `resetEmergency()` (API + display) senza reboot | `SafetyManager`, `APIHandler`, `DisplayManager` | trip → reset senza spegnere |
| F5 | Distinguere setpoint utente (`TEMP_MIN/MAX` 15-40 °C) da limiti di sicurezza; documentare la differenza | `Config.h:74-77,117-118` | `docs/HARDWARE.md` + `docs/ARCHITECTURE.md` allineati |

### P3 — Processo e infrastruttura

| ID | Lavoro | Done |
|---|---|---|
| I1 | `firmware/.pio/` e `firmware/data/` fuori da git (già in `.gitignore`, ma tracciati) | `git ls-files firmware/.pio` vuoto |
| I2 | CI GitHub Actions: `pio run -e wokwi`, `npm ci && npm run build`, test di deriva contratto | PR rossa su build rotta |
| I3 | Tier di test: Host (Wokwi, esistente) · Target (smoke su hardware reale: boot, I2C `0x44`, lettura SHT40, SSR off a carico scollegato) · Bench (SSR + carico + monitor) · Field | checklist per tier in `docs/` |
| I4 | Allineare i doc alla realtà: pin 26/25, "LVGL 9.x" inesistente, websocket, watchdog, `upload_port = COM3` | nessuna divergenza intent/reality nota |
| I5 | Documentare la gestione segreti e la rotazione in `docs/DEPLOYMENT.md` | procedura scritta |

### P4 — Verifica finale

| ID | Lavoro | Done |
|---|---|---|
| V1 | Wokwi: scenario slider SHT4x → TFT + web (pronto in `/tmp/opencode/sensor-sync-probe.cjs`, bloccato dalla quota) | sincronizzazione osservata su entrambi i display |
| V2 | `tools/verify-wokwi.sh` completo verde (step 4 headless incluso) | exit 0 |
| V3 | Test cross-origin su **Safari iOS reale** (pagina Vercel → device LAN) | esito documentato; CORS abilitato solo se passa |
| V4 | Test remoto end-to-end con credenziali reali (comando da 4G simulato) | setpoint applicato da remoto |

## 5. Ordine di esecuzione

1. **P0** (sicurezza) — richiede revisione umana del diff.
2. **P1** (sync) — sblocca l'uso del sistema, indipendente dal resto.
3. **P2** (safety) — revisione umana di `SafetyManager.cpp`.
4. **P3** (processo) — I1/I2/I4 subito, I3 quando c'è hardware.
5. **P4** (verifica) — dopo P1/P2, V3/V4 quando c'è rete/hardware.

## 6. Rischi e questioni aperte

- **Mixed content su iOS**: non verificato; se Safari blocca, la pagina Vercel non potrà mai comandare la LAN → resta solo MQTT (già il default proposto).
- **Quota Wokwi**: esaurita; V1/V2 ripartono quando torna.
- **Rotazione segreti**: richiede accesso alla console HiveMQ e al router (azione umana, non automatizzabile).
- **Aggiunta di un backend Vercel** (S4): introduce un pezzo nuovo; alternative = credenziali broker per-dispositivo con ACL ristretta (meno codice, ma password ancora nel browser).

## 7. Domande rimaste

1. CORS sul device: lasciarlo **disattivato** (default sicuro) e usare solo UI-from-device in locale, o abilitarlo per l'origine Vercel dopo il test iOS?
2. S4: funzione serverless Vercel (raccomandata) o credenziali broker con ACL ristretta?
3. Quante persone/device devono comandare in remoto (per dimensionare login/ACL)?
4. L'hardware reale (SSR, carico, SHT40 sulla cella) è disponibile per i test Target/Bench, e quando?
5. I segreti attuali sono da considerare compromessi (repo pubblico su GitHub)? La rotazione va fatta prima di ogni altra cosa?
