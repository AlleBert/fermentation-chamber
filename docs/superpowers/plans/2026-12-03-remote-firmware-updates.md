# Aggiornamenti firmware remoti dalla dashboard

> **Stato (2026-12-03):** questo documento resta il riferimento per i *requisiti*
> e per la tabella di accettazione, ma il **disegno è superato** da
> `2026-12-03-unified-hardening-and-remote-updates.md`. Le sezioni 3 e 5 sono
> sostituite: niente servizio amministrativo su Vercel, niente database di
> release/richieste, niente sessioni e ruoli lato server. Il metodo unico scelto
> è device-pull: manifest firmato servito da GitHub Releases, richiesta che arriva
> dal canale di controllo già autenticato (MQTT, o REST in locale), rollback a
> livello applicativo con contatore di tentativi in NVS, USB come percorso di
> recupero. Le sezioni 1, 2, 4 e 6 restano valide e sono riprese lì.

**Obiettivo** — Installare dalla sezione Impostazioni → Aggiornamenti una release approvata sulla cella di lievitazione, seguirne l'esito e recuperare l'ultima versione funzionante in caso di errore.

**Architettura** — GitHub Actions compila e firma. Un servizio amministrativo su Vercel espone release, richieste e stato. L'ESP32 legge la richiesta per il proprio dispositivo via HTTPS in uscita, verifica l'immagine e scrive lo slot inattivo. HiveMQ continua a trasportare controllo e telemetria. Il dispositivo registra l'esito anche se la dashboard è chiusa.

**Ambito della prima versione** — Firmware applicativo e cronologia dei tentativi. Il sito Vercel ha il suo deploy. LittleFS contiene interfaccia locale e dati operativi e richiede un flusso dedicato prima di poterlo aggiornare dalla stessa schermata. Le modifiche a bootloader e partizioni si fanno inizialmente via USB.

## 1. Rimuovere e ruotare le credenziali

- [x] Spostare la configurazione di build fuori dal sorgente versionato. Meccanismo adottato: `.env` ignorato da Git → `tools/gen-secrets.js` → `firmware/include/secrets.h` ignorato, con `secrets.h.example` come template e default vuoti fail-closed in `Config.h`. (Un secondo meccanismo, `LocalConfig.h`, era stato introdotto in parallelo ed è stato rimosso: una sola fonte.) Consentire le build senza credenziali e mantenere le opzioni simulate di Wokwi.
- [ ] Verificare che gli artefatti già distribuiti e la cronologia non forniscano credenziali ancora valide. Bloccare la pubblicazione di binari personalizzati. Abilitare scansione segreti e protezione dai push dove disponibili.
- [ ] HiveMQ: creare credenziali distinte per ESP32 e operatori con permessi minimi per dispositivo. Aggiornare e verificare scheda e dashboard. Revocare le vecchie credenziali dopo il passaggio, oppure revocarle subito se si osserva un uso estraneo.
- [ ] Wi-Fi: organizzare la rotazione con chi ha accesso al router. Preparare accesso USB alla scheda prima di cambiare password. Verificare Wi-Fi, MQTT e controllo locale con i nuovi valori. Tenere eventuali backup e binari personalizzati in un luogo privato.
- [ ] Firmware distribuibile: migrare Wi-Fi, identità dispositivo e credenziali di rete a una configurazione persistente provisionata localmente. Tarare ACL, protezione locale dei dati e recupero dei valori in fabbrica. Verificare che una build pulita sia installabile su due schede con configurazioni diverse senza perdere la loro identità.
- [ ] Prerequisito all'apertura dei rilasci: credenziali vecchie revocate e assenza di segreti operativi nel sorgente, nei log e nell'artefatto firmato.

## 2. Verificare hardware, bootloader e recupero

- [ ] Su una scheda con la stessa configurazione della cella, identificare firmware, capacità flash, layout effettivo, slot corrente, dimensione del binario e impostazione rollback del bootloader. Registrare risultati e procedura USB per ripristinare l'ultima versione funzionante senza cancellare i dati.
- [ ] In `firmware/platformio.ini` fissare versioni riproducibili di piattaforma e toolchain. Compilare `esp32dev` e `wokwi`. Far fallire la CI se l'applicazione eccede lo slot effettivo, considerando anche la firma.
- [ ] Provare boot di un'app valida e rollback di un'app che non si conferma. Se il bootloader Arduino attuale non ha il supporto richiesto, preparare e collaudare un bootloader compatibile per il bootstrap USB prima di attivare OTA in produzione.
- [ ] Mettere i percorsi ArduinoOTA e `POST /api/ota` fuori dalla build di produzione o dietro manutenzione locale autenticata. Togliere l'upload locale dalla dashboard pubblicata. Conservare il recupero via USB.

## 3. Produrre release firmate da GitHub

- [ ] Creare `.github/workflows/firmware-release.yml` con esecuzione manuale e ambiente protetto per la firma. Costruire da commit identificato con dipendenze fissate, pubblicare il solo binario applicativo in un archivio immutabile e dare al workflow i soli permessi necessari.
- [ ] Generare un manifest firmato con release ID, versione, SHA del commit, hardware/layout compatibile, URL, lunghezza e SHA-256 dell'immagine. Distribuire la chiave pubblica nel firmware. Proteggere la chiave di firma e prevedere una procedura di rotazione. Servire file e manifest via HTTPS con un host verificabile dal dispositivo.
- [ ] Tenere distinte le operazioni di pubblicazione e installazione. Una release pubblicata diventa selezionabile in Impostazioni e diventa installabile sulla cella soltanto dopo una richiesta autorizzata.
- [ ] Verificare che file alterati, release incompatibili o asset mancanti falliscano prima dell'attivazione.

## 4. Implementare manutenzione e stato sul dispositivo

- [ ] Aggiungere `firmware/include/FirmwareUpdateManager.h` e `firmware/src/FirmwareUpdateManager.cpp`. Collegare il servizio a `main.cpp`, `ControlLogic`, `HardwareManager` e `SafetyManager`. Esporre lo stato su REST locale e MQTT, aggiornando i contratti in `shared/`.
- [ ] Polling HTTPS con identità per dispositivo, trust store, timeout e tentativi limitati. Accettare al massimo una richiesta in corso per cella, con ID, scadenza, lease e deduplicazione persistente. Il firmware riconcilia la richiesta dopo il reboot. La scadenza evita che un dispositivo rimasto offline installi molto più tardi.
- [ ] Prima di scrivere, verificare spazio e compatibilità. Rinviare durante programma attivo o autotune. Entrare in uno stato di manutenzione centralizzato che spegne le uscite e impedisce riattivazioni da MQTT, REST o display. Verificare il comportamento dei GPIO durante reset. Usare download in streaming con timeout, senza bloccare il ciclo di controllo o usare l'intero binario in RAM.
- [ ] Verificare firma del manifest e corrispondenza di dimensione e hash prima di selezionare lo slot. Se il trasferimento fallisce, annullare la scrittura, registrare l'errore e mantenere la versione corrente.
- [ ] Al primo avvio, tenere le uscite a riposo fino ai check locali. Verificare letture valide, ciclo di controllo, configurazione e persistenza. Confermare subito dopo i check. Registrare il rollback e ripubblicare l'esito quando ritorna la rete. Un guasto temporaneo di HiveMQ o Internet non è un guasto del controllo locale. Preservare i formati NVS/LittleFS durante la finestra di rollback e gestire un mount fallito senza formattazione automatica.
- [ ] Distinguere gli stati in attesa, rinviato, download, verifica, riavvio, verifica del primo avvio, completato, errore, annullato e rollback. Pubblicare ID richiesta, versione precedente, versione effettiva, orario e causa sintetica. Accettare annullamento fino alla presa in carico.

## 5. Aggiungere Impostazioni → Aggiornamenti

- [ ] Aggiungere una scheda in `webapp/src/components/Settings.tsx` e un componente dedicato. Mostrare versione installata, ultima comunicazione della cella, release compatibili, note di rilascio, stato e cronologia. Disabilitare l'avvio per dispositivi offline o con operazione in corso, mostrando la causa. Chiedere conferma esplicita con versione e dispositivo.
- [ ] Aggiungere API server-side nel progetto Vercel e un archivio persistente per release, dispositivi e richieste. Usare sessioni utente e controllo del ruolo manutentore sul server per ogni mutazione. Le credenziali di GitHub, la firma e le autorizzazioni OTA non passano al browser. Usare API distinte e credenziali per il dispositivo. Registrare chi ha autorizzato e quale release.
- [ ] La dashboard invia l'ID di una release già approvata. Il server valida compatibilità, deduplicazione e autorizzazione. L'ESP32 acquisisce la richiesta dal server. Evitare URL o file arbitrari dal browser e campi di aggiornamento nei topic MQTT già accessibili agli operatori ordinari. Quando si ricarica la pagina, recuperare lo stato persistente. Timeout in UI significa stato non confermato finché non arriva un esito verificabile.
- [ ] Verificare due ruoli reali. L'operatrice può continuare a controllare temperatura e umidità e vedere lo stato. Il manutentore può autorizzare l'installazione e consultare gli esiti.

## 6. Collaudare e distribuire

| Caso | Accettazione |
| --- | --- |
| Release valida | Dashboard e dispositivo convergono sulla nuova versione confermata dopo il boot. |
| Firma, hash o target errato | Lo slot corrente resta avviabile e l'esito riporta la causa. |
| Wi-Fi o alimentazione interrotti | Il dispositivo riparte da una versione valida e riconcilia l'esito al ritorno della rete. |
| Nuova app che non si conferma | Il bootloader avvia la versione precedente. L'esito mostra rollback e versione reale. |
| Programma o autotune in corso | Aggiornamento rinviato. Restano applicabili i vincoli di scadenza. |
| Comando duplicato, ruolo insufficiente o due browser | Una richiesta valida al massimo per dispositivo. Il server blocca le altre. |
| Programmi, preset, PID e UI locale | Disponibili dopo aggiornamento e rollback, con API compatibili. |
| Uscite e watchdog | Verifica su hardware di prova durante scrittura, riavvio e ripristino, prima di collegare la procedura alla cella in uso. |

- [ ] Eseguire build pulita dei due ambienti, build web e test automatici per autorizzazione, deduplicazione e transizioni critiche. Wokwi è utile per logica e UI. Firmware, flash e uscite vanno verificati sulla scheda fisica.
- [ ] Fare un rilascio su una scheda di prova, poi il bootstrap della cella con accesso fisico disponibile. Eseguire un secondo rilascio da Vercel con dispositivo fuori dalla rete del manutentore.
- [ ] Estensione successiva per altri componenti. Mostrare la versione dell'interfaccia locale in Aggiornamenti. Progettare aggiornamenti LittleFS per singoli asset con staging, compatibilità e recupero, preservando i dati. Valutare aggiornamento dell'interfaccia locale e firmware come release indipendenti. Il deploy della webapp Vercel resta gestito dal suo flusso di pubblicazione.
