# Analisi Tecnica: File Management Chain e boot.js Lifecycle

## Executive Summary

Questo documento traccia l'intera catena di gestione dei file dal build Vite al deployment su ESP32, con focus specifico sul ciclo di vita di `boot.js`. L'analisi rivela **problemi critici** nella configurazione attuale che impediscono il corretto funzionamento del boot loader indipendente.

---

## 1. Sequential Flowchart: File Management Chain

```
┌─────────────────────────────────────────────────────────────────┐
│ PHASE 1: SOURCE FILES                                           │
├─────────────────────────────────────────────────────────────────┤
│ webapp/src/boot.js          (Pure JS, no compilation)          │
│ webapp/src/main.tsx         (React entry point)                 │
│ webapp/index.html           (References /src/boot.js)           │
│ webapp/vite.config.ts       (Config: exclude boot.js from React)│
└─────────────────────────────────────────────────────────────────┘
                              │
                              ▼
┌─────────────────────────────────────────────────────────────────┐
│ PHASE 2: BUILD PROCESS (npm run build)                          │
├─────────────────────────────────────────────────────────────────┤
│ 1. TypeScript Compilation (tsc)                                 │
│ 2. Vite Build Process:                                          │
│    ├─ React Plugin: EXCLUDES src/boot.js (line 9)              │
│    ├─ Rollup Bundling: PROCESSES boot.js anyway                │
│    │  └─ Creates: dist/assets/boot-tNNXfwgM.js                 │
│    │     └─ Transforms imports to Vite chunk system             │
│    │     └─ Adds __vite__mapDeps() dependencies                 │
│    ├─ Minification (esbuild)                                    │
│    └─ Compression Plugin:                                       │
│       └─ Creates .gz versions (threshold: 512 bytes)            │
│       └─ Keeps original files (deleteOriginFile: false)         │
│                                                                 │
│ OUTPUT: webapp/dist/                                            │
│   ├─ index.html (references /assets/index-*.js)                │
│   ├─ assets/                                                    │
│   │  ├─ boot-tNNXfwgM.js          (Vite-processed chunk)       │
│   │  ├─ boot-tNNXfwgM.js.gz       (Compressed)                 │
│   │  ├─ index-DDjPk5yL.js         (App bundle)                 │
│   │  ├─ index-DDjPk5yL.js.gz                                    │
│   │  ├─ vendor-DYggK-w9.js        (Vendor bundle)               │
│   │  ├─ vendor-DYggK-w9.js.gz                                   │
│   │  └─ index-DxFN_d2w.css.gz    (Styles)                      │
│   └─ logo.svg.gz                                                │
└─────────────────────────────────────────────────────────────────┘
                              │
                              ▼
┌─────────────────────────────────────────────────────────────────┐
│ PHASE 3: DEPLOYMENT (tools/build-and-deploy.js)                │
├─────────────────────────────────────────────────────────────────┤
│ 1. Clean firmware/data directory                                 │
│ 2. Copy boot.js from webapp/src/boot.js                         │
│    └─ Destination: firmware/data/boot.js (UNCOMPILED)           │
│ 3. Copy all .gz files from webapp/dist/                         │
│    └─ Includes: assets/boot-tNNXfwgM.js.gz (Vite-processed)     │
│                                                                 │
│ OUTPUT: firmware/data/                                          │
│   ├─ boot.js                    (Source, uncompiled)            │
│   ├─ index.html.gz              (References Vite chunks)       │
│   ├─ logo.svg.gz                                                │
│   └─ assets/                                                    │
│      ├─ boot-tNNXfwgM.js.gz     (Vite-processed, compressed)    │
│      ├─ index-DDjPk5yL.js.gz                                    │
│      ├─ vendor-DYggK-w9.js.gz                                    │
│      └─ index-DxFN_d2w.css.gz                                   │
└─────────────────────────────────────────────────────────────────┘
                              │
                              ▼
┌─────────────────────────────────────────────────────────────────┐
│ PHASE 4: ESP32 FILESYSTEM (LittleFS)                            │
├─────────────────────────────────────────────────────────────────┤
│ Uploaded via: pio run --target uploadfs                         │
│ All files from firmware/data/ → ESP32 LittleFS                  │
└─────────────────────────────────────────────────────────────────┘
                              │
                              ▼
┌─────────────────────────────────────────────────────────────────┐
│ PHASE 5: RUNTIME (Browser Request)                              │
├─────────────────────────────────────────────────────────────────┤
│ 1. Browser requests: GET /                                      │
│ 2. ESP32 WebServer (WebSrv.cpp:76) → /index.html                │
│ 3. Server checks: index.html.gz exists?                         │
│    └─ YES: Serves with Content-Encoding: gzip                  │
│ 4. Browser parses index.html                                    │
│    └─ Finds: <script src="/assets/index-*.js">                  │
│ 5. Browser requests: GET /assets/index-*.js                     │
│ 6. Server serves: index-DDjPk5yL.js.gz                          │
│ 7. index-DDjPk5yL.js imports: ./boot-tNNXfwgM.js                 │
│    └─ PROBLEM: This is Vite-processed, not independent boot     │
└─────────────────────────────────────────────────────────────────┘
```

---

## 2. boot.js Lifecycle Analysis

### 2.1 Source File (`webapp/src/boot.js`)

**Caratteristiche:**
- Pure JavaScript (no TypeScript/JSX)
- Size: ~4.5 KB (uncompressed)
- Purpose: Minimal boot loader with splash screen
- Imports: `react`, `react-dom/client`, `./main.tsx`

**Codice chiave:**
```javascript
await import('react');
await import('react-dom/client');
await import('./main.tsx');  // ← This path won't work at runtime
```

### 2.2 Vite Processing

**Configurazione (`vite.config.ts:9`):**
```typescript
react({
    exclude: /src\/boot\.js$/,  // ← Excludes from React plugin
})
```

**Problema identificato:**
- L'exclusion dal React plugin **NON** previene il processing da Rollup
- Vite processa comunque `boot.js` come entry point quando referenziato in `index.html`
- Rollup trasforma gli import in chunk references

**Output Vite (`dist/assets/boot-tNNXfwgM.js`):**
```javascript
// Vite aggiunge dependency mapping
const __vite__mapDeps = (i, m=__vite__mapDeps, ...) => ...;

// Import trasformati in chunk references
await import("./vendor-DYggK-w9.js").then(t => t.i);
await import("./index-DDjPk5yL.js").then(t => t.m);
```

**Verifica:**
- ✅ File esiste: `webapp/dist/assets/boot-tNNXfwgM.js`
- ✅ Size: ~2.1 KB (minified)
- ❌ **Dipendenza da Vite chunk system**: `__vite__mapDeps()`
- ❌ **Import paths trasformati**: Non più `./main.tsx` ma chunk references

### 2.3 Deployment Process

**Script (`tools/build-and-deploy.js:36-43`):**
```javascript
// Copy boot.js from source (uncompiled)
const bootJsSrc = path.join(WEBAPP_DIR, 'src', 'boot.js');
const bootJsDest = path.join(FIRMWARE_DATA_DIR, 'boot.js');
fs.copyFileSync(bootJsSrc, bootJsDest);
```

**Risultato:**
- ✅ `firmware/data/boot.js` = Source file (uncompiled)
- ✅ `firmware/data/assets/boot-tNNXfwgM.js.gz` = Vite-processed chunk

**Problema:**
- Due versioni di boot.js coesistono
- `index.html.gz` referenzia la versione Vite-processed
- La versione source non è mai utilizzata

### 2.4 Runtime Behavior

**Request Flow:**
1. Browser: `GET /` → Server: `index.html.gz`
2. Browser: `GET /assets/index-DDjPk5yL.js` → Server: `index-DDjPk5yL.js.gz`
3. `index-DDjPk5yL.js` contiene: `import "./boot-tNNXfwgM.js"`
4. Browser: `GET /assets/boot-tNNXfwgM.js` → Server: `boot-tNNXfwgM.js.gz`

**Verifica funzionamento:**
- ✅ File serviti correttamente
- ✅ Content-Encoding: gzip applicato
- ❌ **boot.js NON è indipendente**: dipende da Vite chunks
- ❌ **boot.js source non è mai caricato**: solo la versione Vite-processed

---

## 3. Compression Handling Documentation

### 3.1 Compression Plugin Configuration

**File:** `webapp/vite.config.ts:11-17`
```typescript
viteCompression({
    algorithm: 'gzip',
    ext: '.gz',
    deleteOriginFile: false,  // ← Keeps both versions
    threshold: 512,            // ← Only files > 512 bytes
    filter: /\.(js|mjs|json|css|html|svg)$/i
})
```

**Comportamento:**
- Crea `.gz` per tutti i file matching il pattern
- Mantiene file originali (non li elimina)
- Solo file > 512 bytes vengono compressi

### 3.2 File Coexistence

**In `webapp/dist/`:**
```
boot-tNNXfwgM.js          (Original, ~2.1 KB)
boot-tNNXfwgM.js.gz        (Compressed, ~0.8 KB)
```

**In `firmware/data/`:**
```
boot.js                    (Source, uncompiled, ~4.5 KB)
assets/boot-tNNXfwgM.js.gz (Vite-processed, compressed, ~0.8 KB)
```

**Nota:** Il file originale `boot-tNNXfwgM.js` NON viene copiato in `firmware/data/` perché lo script copia solo `.gz` files (line 98).

### 3.3 Web Server Compression Handling

**File:** `firmware/src/WebSrv.cpp:98-113`

**Algoritmo:**
```cpp
String gzPath = path + ".gz";
bool gzExists = LittleFS.exists(gzPath);
bool fileExists = LittleFS.exists(path);

if (gzExists || fileExists) {
    String finalPath = gzExists ? gzPath : path;
    AsyncWebServerResponse *response = 
        request->beginResponse(LittleFS, finalPath, contentType);
    
    if (gzExists) {
        response->addHeader("Content-Encoding", "gzip");
    }
    // ...
}
```

**Comportamento:**
1. Controlla prima se esiste `.gz` version
2. Se esiste, serve quella con `Content-Encoding: gzip`
3. Altrimenti serve file originale
4. Browser decompressa automaticamente

**Verifica:**
- ✅ Preferenza per `.gz` version
- ✅ Header `Content-Encoding` impostato correttamente
- ✅ Fallback a file originale se `.gz` non esiste

---

## 4. Web Server Behavior Analysis

### 4.1 Path Resolution

**File:** `firmware/src/WebSrv.cpp:70-124`

**Route Handler:** `server.onNotFound()`

**Algoritmo:**
```cpp
String url = request->url();
if (url.startsWith("/api/")) return;  // API handled separately

String path = url;
if (path == "/") path = "/index.html";  // Root → index.html

// Content-Type detection based on extension
String contentType = "text/plain";
if (path.endsWith(".html")) contentType = "text/html";
else if (path.endsWith(".js")) contentType = "application/javascript";
// ... etc
```

**Verifica:**
- ✅ Root path (`/`) → `/index.html`
- ✅ Content-Type basato su estensione
- ✅ Supporto per `.gz` files con compression header

### 4.2 Content-Type Mapping

| Extension | Content-Type                |
|-----------|----------------------------|
| `.html`   | `text/html`                |
| `.css`    | `text/css`                 |
| `.js`     | `application/javascript`   |
| `.json`   | `application/json`         |
| `.svg`    | `image/svg+xml`            |
| `.png`    | `image/png`                |
| `.jpg`    | `image/jpeg`               |
| `.ico`    | `image/x-icon`             |
| Default   | `text/plain`                |

**Verifica:**
- ✅ Tutti i tipi comuni supportati
- ✅ JavaScript files serviti con tipo corretto

### 4.3 Request Flow Example

**Scenario:** Browser carica l'applicazione

```
1. GET /
   → Server: path = "/index.html"
   → Check: index.html.gz exists? YES
   → Response: index.html.gz
   → Headers: Content-Type: text/html, Content-Encoding: gzip

2. Browser parses index.html, finds:
   <script src="/assets/index-DDjPk5yL.js">
   
3. GET /assets/index-DDjPk5yL.js
   → Server: path = "/assets/index-DDjPk5yL.js"
   → Check: index-DDjPk5yL.js.gz exists? YES
   → Response: index-DDjPk5yL.js.gz
   → Headers: Content-Type: application/javascript, Content-Encoding: gzip

4. Browser executes index-DDjPk5yL.js, finds:
   import "./boot-tNNXfwgM.js"
   
5. GET /assets/boot-tNNXfwgM.js
   → Server: path = "/assets/boot-tNNXfwgM.js"
   → Check: boot-tNNXfwgM.js.gz exists? YES
   → Response: boot-tNNXfwgM.js.gz
   → Headers: Content-Type: application/javascript, Content-Encoding: gzip
```

---

## 5. Current Implementation Issues

### 5.1 Issue #1: boot.js Non È Indipendente

**Problema:**
- `boot.js` è processato da Vite come chunk
- Dipende da `__vite__mapDeps()` e chunk system
- Non può funzionare standalone

**Evidenza:**
```javascript
// dist/assets/boot-tNNXfwgM.js
const __vite__mapDeps = ...;  // ← Vite dependency
await import("./vendor-DYggK-w9.js").then(t => t.i);  // ← Chunk reference
```

**Impatto:**
- ❌ Non può essere usato come boot loader indipendente
- ❌ Dipende da altri chunk Vite per funzionare
- ❌ Il file source in `firmware/data/boot.js` non è mai utilizzato

### 5.2 Issue #2: Import Paths Non Risolvibili

**Problema:**
Il source `boot.js` contiene:
```javascript
await import('./main.tsx');  // ← Path non esiste a runtime
```

**A runtime:**
- File system ESP32 non ha `main.tsx`
- Solo chunk files esistono: `index-DDjPk5yL.js`, `vendor-DYggK-w9.js`
- Import fallisce

**Impatto:**
- ❌ Boot loader source non può funzionare
- ❌ Necessario usare chunk references

### 5.3 Issue #3: Duplicazione File

**Problema:**
- `firmware/data/boot.js` (source, non usato)
- `firmware/data/assets/boot-tNNXfwgM.js.gz` (Vite-processed, usato)

**Impatto:**
- ⚠️ Spazio filesystem sprecato (~4.5 KB)
- ⚠️ Confusione su quale file è effettivamente utilizzato

### 5.4 Issue #4: index.html Non Referenzia boot.js

**Problema:**
`dist/index.html` contiene:
```html
<script type="module" crossorigin src="/assets/index-DDjPk5yL.js"></script>
```

**Non contiene:**
```html
<script type="module" src="/boot.js"></script>  <!-- ← Missing -->
```

**Impatto:**
- ❌ Boot loader non viene caricato direttamente
- ❌ Viene caricato solo come dependency di `index-DDjPk5yL.js`
- ❌ Nessun controllo sulla sequenza di caricamento

### 5.5 Issue #5: Module Script Compatibility

**Problema:**
- `boot.js` usa `import()` dinamici
- Chunk Vite usa `import` statici con path relativi
- Browser deve supportare ES modules

**Verifica:**
- ✅ Browser moderni supportano ES modules
- ⚠️ Path resolution dipende da base URL
- ⚠️ Chunk references potrebbero non risolversi se base URL cambia

---

## 6. Proposed Solution: Independent Minimal Boot Page

### 6.1 Obiettivi

1. **Boot loader completamente indipendente**
   - Nessuna dipendenza da Vite chunks
   - Nessuna dipendenza da `__vite__mapDeps()`
   - Funziona standalone

2. **Minimal footprint**
   - Size < 3 KB (compressed)
   - Caricamento immediato
   - Splash screen durante load

3. **Sequential loading**
   - Boot → Vendor → App
   - Feedback visivo per ogni fase

### 6.2 Architettura Proposta

```
┌─────────────────────────────────────────┐
│ index.html                               │
│   <script src="/boot.js"></script>       │  ← Direct reference
└─────────────────────────────────────────┘
              │
              ▼
┌─────────────────────────────────────────┐
│ boot.js (Independent)                    │
│   - Splash screen                        │
│   - Dynamic import sequence:              │
│     1. /assets/vendor-*.js               │
│     2. /assets/index-*.js                 │
└─────────────────────────────────────────┘
```

### 6.3 Implementation Steps

#### Step 1: Creare boot.js Indipendente

**File:** `webapp/src/boot-standalone.js`

```javascript
// Boot Shell - Completely Independent
// No Vite dependencies, direct chunk imports

const style = document.createElement('style');
style.textContent = `
  /* ... existing styles ... */
`;
document.head.appendChild(style);

const root = document.querySelector('#root');
root.innerHTML = `
  <div class="boot-screen">
    <!-- ... existing HTML ... -->
  </div>
`;

(async () => {
    const status = document.getElementById('status');
    const updateStatus = (msg) => {
        if (status) {
            status.classList.add('fade-out');
            setTimeout(() => {
                status.innerText = msg;
                status.classList.remove('fade-out');
            }, 300);
        }
    };

    try {
        // Phase 1: Load vendor chunk
        updateStatus("Caricamento librerie...");
        const vendorModule = await import('/assets/vendor-DYggK-w9.js');
        
        // Phase 2: Load app chunk
        updateStatus("Avvio applicazione...");
        await import('/assets/index-DDjPk5yL.js');
        
        updateStatus("Inizializzazione interfaccia...");
    } catch (e) {
        console.error("Boot failed", e);
        if (status) {
            status.innerHTML = `Errore di caricamento.<br/>
                <span style="font-size:0.75rem; opacity:0.7">
                    Controlla la connessione WiFi.
                </span>`;
            status.style.color = "#EF4444";
        }
    }
})();
```

**Differenze chiave:**
- ✅ Import paths assoluti: `/assets/vendor-*.js`
- ✅ Nessuna dipendenza da Vite helpers
- ✅ Chunk names hardcoded (o dinamici via manifest)

#### Step 2: Escludere boot.js da Vite Processing

**File:** `webapp/vite.config.ts`

```typescript
export default defineConfig({
    plugins: [
        react({
            exclude: /src\/boot.*\.js$/,  // Exclude all boot variants
        }),
        // ... compression plugin
    ],
    build: {
        // ... existing config
        rollupOptions: {
            input: {
                main: resolve(__dirname, 'index.html'),
                // DO NOT include boot.js as entry point
            },
            output: {
                // ... existing manualChunks
                // Remove boot.js from chunking
            },
        },
    },
})
```

#### Step 3: Modificare index.html per Referenziare boot.js

**File:** `webapp/index.html`

```html
<!doctype html>
<html lang="en">
<head>
  <!-- ... existing head ... -->
</head>
<body>
  <div id="root"></div>
  
  <!-- Boot loader - loaded first, independent -->
  <script type="module" src="/boot.js"></script>
  
  <!-- Main app - loaded by boot.js -->
  <!-- REMOVED: <script type="module" src="/src/boot.js"></script> -->
</body>
</html>
```

#### Step 4: Aggiornare Build Script

**File:** `tools/build-and-deploy.js`

```javascript
// Step 1: Copy standalone boot.js
const bootStandaloneSrc = path.join(WEBAPP_DIR, 'src', 'boot-standalone.js');
const bootJsDest = path.join(FIRMWARE_DATA_DIR, 'boot.js');
if (fs.existsSync(bootStandaloneSrc)) {
    fs.copyFileSync(bootStandaloneSrc, bootJsDest);
    console.log(`  📄 boot.js (standalone)           (${(fs.statSync(bootStandaloneSrc).size / 1024).toFixed(2)} KB)`);
}

// Step 2: Copy all .gz files (existing logic)
// ...

// Step 3: Generate chunk manifest (optional, for dynamic chunk resolution)
// This allows boot.js to discover chunk names at runtime
```

#### Step 5: Chunk Name Resolution (Opzionale)

**Problema:** Chunk names cambiano ad ogni build (`vendor-DYggK-w9.js` → hash dinamico)

**Soluzione A: Manifest File**
```javascript
// Generate manifest.json during build
// boot.js reads manifest to find actual chunk names
const manifest = await fetch('/assets/manifest.json').then(r => r.json());
const vendorChunk = manifest['vendor.js'];
const appChunk = manifest['index.js'];
```

**Soluzione B: Hardcoded Pattern**
```javascript
// boot.js scans assets directory
const assets = await fetch('/assets/').then(r => r.text());
const vendorMatch = assets.match(/vendor-[^"]+\.js/);
const appMatch = assets.match(/index-[^"]+\.js/);
```

**Soluzione C: Build-time Injection**
```javascript
// vite.config.ts injects chunk names into boot.js
// During build, replace placeholders with actual chunk names
```

### 6.4 Alternative: Vite Plugin per Boot.js

**Approccio più elegante:** Creare un Vite plugin che:
1. Copia `boot.js` in `dist/` senza processing
2. Inietta chunk names nel file
3. Mantiene file indipendente

**File:** `webapp/vite-plugin-boot.js`

```javascript
export function bootPlugin() {
    return {
        name: 'boot-loader',
        generateBundle(options, bundle) {
            // Find vendor and app chunks
            const vendorChunk = Object.keys(bundle).find(k => k.includes('vendor'));
            const appChunk = Object.keys(bundle).find(k => k.includes('index') && k.endsWith('.js'));
            
            // Read boot.js source
            const bootSource = fs.readFileSync('src/boot-standalone.js', 'utf8');
            
            // Replace placeholders
            const bootProcessed = bootSource
                .replace('__VENDOR_CHUNK__', vendorChunk)
                .replace('__APP_CHUNK__', appChunk);
            
            // Emit as boot.js (not processed by other plugins)
            this.emitFile({
                type: 'asset',
                fileName: 'boot.js',
                source: bootProcessed
            });
        }
    };
}
```

### 6.5 Verifica Soluzione

**Test Checklist:**
- [ ] `boot.js` è indipendente (no Vite dependencies)
- [ ] `boot.js` carica correttamente vendor e app chunks
- [ ] Splash screen appare durante loading
- [ ] Error handling funziona se chunks mancanti
- [ ] Size < 3 KB (compressed)
- [ ] Funziona su ESP32 filesystem

---

## 7. Recommendations

### 7.1 Immediate Actions

1. **Implementare boot.js standalone** (Step 1-3)
2. **Rimuovere boot.js da Vite processing** (Step 2)
3. **Aggiornare index.html** (Step 3)
4. **Testare su ESP32** (Step 6.5)

### 7.2 Long-term Improvements

1. **Chunk manifest system** per dynamic resolution
2. **Vite plugin custom** per boot.js handling
3. **Build-time validation** per verificare boot.js independence
4. **Documentation** per mantenere coerenza

### 7.3 Monitoring

- Monitorare size di `boot.js` (target: < 3 KB compressed)
- Verificare che non ci siano regressioni in loading time
- Testare su diversi browser e dispositivi

---

## 8. Conclusion

L'analisi rivela che **boot.js attualmente NON è indipendente** e dipende dal sistema di chunk Vite. La soluzione proposta crea un boot loader completamente standalone che:

1. ✅ Funziona indipendentemente da Vite
2. ✅ Mantiene minimal footprint
3. ✅ Fornisce feedback visivo durante loading
4. ✅ Gestisce errori gracefully

L'implementazione richiede modifiche a:
- `webapp/src/boot-standalone.js` (nuovo file)
- `webapp/vite.config.ts` (exclusion migliorata)
- `webapp/index.html` (reference diretta)
- `tools/build-and-deploy.js` (copy logic)

**Priorità:** Alta - Il boot loader attuale non funziona come intended.

---

## Appendice A: File Size Analysis

| File | Location | Size (uncompressed) | Size (compressed) |
|------|----------|---------------------|-------------------|
| `boot.js` (source) | `webapp/src/` | 4.5 KB | N/A |
| `boot-tNNXfwgM.js` (Vite) | `webapp/dist/assets/` | 2.1 KB | 0.8 KB |
| `index-DDjPk5yL.js` | `webapp/dist/assets/` | ~180 KB | ~45 KB |
| `vendor-DYggK-w9.js` | `webapp/dist/assets/` | ~250 KB | ~65 KB |

**Target per boot.js standalone:** < 3 KB (uncompressed), < 1 KB (compressed)

---

## Appendice B: Vite Chunk System Reference

Vite usa un sistema di chunk basato su:
- **Manual chunks** (definiti in `rollupOptions.output.manualChunks`)
- **Code splitting** automatico
- **Dependency mapping** (`__vite__mapDeps`)

Il boot loader deve evitare queste dipendenze per essere indipendente.

---

**Documento generato:** Analisi completa del file management chain
**Data:** 2024
**Versione:** 1.0
