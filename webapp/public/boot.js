// Boot Shell - Pure JavaScript (No TypeScript/JSX compilation)
// Loaded immediately, minimal size, no Vite helpers

// 1. Define styling for the splash screen (Inline to avoid CSS request)
const style = document.createElement('style');
style.textContent = `
  html, body, #root { 
    margin: 0; 
    padding: 0;
    width: 100%;
    height: 100%;
    overflow: hidden;
  }
  body { 
    font-family: 'Inter', sans-serif;
    background: linear-gradient(135deg, #FCEFF2 0%, #FDFBF7 100%) fixed;
  }
  .boot-screen {
    height: 100%; 
    width: 100%;
    display: flex; 
    flex-direction: column;
    align-items: center; 
    justify-content: center; 
    color: #374151;
    min-height: 100vh;
  }
  
  /* Central Composition - Dynamic Sizing */
  .loader-composition {
    position: relative;
    width: 50vmin; 
    height: 50vmin;
    
    min-width: 140px; min-height: 140px;
    max-width: 260px; max-height: 260px;
    
    display: flex; align-items: center; justify-content: center;
    margin-bottom: 5vmin;
  }
  
  .logo {
    width: 65%; 
    height: 65%;
    z-index: 10;
    filter: drop-shadow(0 4px 6px rgba(212, 140, 158, 0.2));
    animation: pulse 3s ease-in-out infinite;
    object-fit: contain;
  }

  .spinner-ring {
    position: absolute;
    inset: 0;
    border: 3px solid rgba(212, 140, 158, 0.1);
    border-top-color: #D48C9E;
    border-left-color: #D48C9E;
    border-radius: 50%;
    animation: spin 1.5s linear infinite;
  }

  /* Status Text */
  .status-container {
    height: 3em; 
    display: flex; align-items: center; justify-content: center;
    width: 90%;
  }
  
  .status-text {
    font-size: clamp(1rem, 4vmin, 1.5rem);
    color: #6B7280; 
    font-weight: 500;
    letter-spacing: 0.025em;
    transition: opacity 0.3s ease, transform 0.3s ease;
    opacity: 1;
    white-space: nowrap;
    transform: translateY(0);
  }
  
  .status-text.fade-out {
    opacity: 0;
    transform: translateY(5px);
  }

  @keyframes spin { to { transform: rotate(360deg); } }
  @keyframes pulse { 0%, 100% { transform: scale(1); } 50% { transform: scale(1.05); } }
`;
document.head.appendChild(style);

// 2. Render HTML
const root = document.querySelector('#root');
root.innerHTML = `
  <div class="boot-screen">
    <div class="loader-composition">
       <div class="spinner-ring"></div>
       <img src="/logo.svg" class="logo" alt="Logo" />
    </div>
    
    <div class="status-container">
      <div id="status" class="status-text">Avvio sistema...</div>
    </div>
  </div>
`;

// 3. Sequential Loader Logic
(async function () {
  const status = document.getElementById('status');
  const updateStatus = (msg) => {
    if (status) {
      status.classList.add('fade-out');
      setTimeout(() => {
        status.innerText = msg;
        status.classList.remove('fade-out');
      }, 200);
    }
  };

  const delay = (ms) => new Promise(resolve => setTimeout(resolve, ms));

  const loadScript = (url) => {
    return new Promise((resolve, reject) => {
      const script = document.createElement('script');
      script.type = 'module';
      script.src = url;
      script.onload = resolve;
      script.onerror = reject;
      document.head.appendChild(script);
    });
  };

  const loadCSS = (url) => {
    return new Promise((resolve) => {
      const link = document.createElement('link');
      link.rel = 'stylesheet';
      link.href = url;
      link.onload = resolve;
      link.onerror = resolve; // Continue anyway
      document.head.appendChild(link);
    });
  };

  try {
    updateStatus("Lettura configurazione...");

    // In current build config, manifest is at .vite/manifest.json
    const response = await fetch('/.vite/manifest.json');
    if (!response.ok) throw new Error("Manifest non trovato");
    const manifest = await response.json();

    // 1. Discovery entry point (usually keyed by 'index.html' or 'src/index.tsx')
    const appEntry = manifest['src/index.tsx'] || manifest['index.html'];
    if (!appEntry) throw new Error("Entry point non trovato nel manifest");

    // 2. Load CSS first
    updateStatus("Caricamento stili...");
    if (appEntry.css) {
      for (const css of appEntry.css) {
        await loadCSS('/' + css);
      }
    }
    await delay(200);

    // 2. Load the main application bundle
    // With manualChunks disabled, this will be one single big file
    updateStatus("Caricamento applicazione...");
    await delay(300); // Give ESP32 more time after CSS
    await loadScript('/' + appEntry.file);

  } catch (err) {
    console.error("Boot error:", err);
    updateStatus("Errore di caricamento. Riprova.");

    // Fallback: try to load main entry if manifest fails
    setTimeout(() => {
      location.reload();
    }, 5000);
  }

  // Monitor for React take-over
  const observer = new MutationObserver((mutations) => {
    const bootScreen = document.querySelector('.boot-screen');
    if (!bootScreen || bootScreen.children.length === 0) {
      observer.disconnect();
    }
  });

  observer.observe(document.getElementById('root'), {
    childList: true,
    subtree: true
  });
})();