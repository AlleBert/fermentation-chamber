// Main Entry Point
// Renders the React app

import React from 'react'
import ReactDOM from 'react-dom/client'
import App from './App.tsx'
import { MqttProvider } from './context/MqttContext'


// Clean up boot screen when React mounts
const bootScreen = document.querySelector('.boot-screen') as HTMLElement | null;
if (bootScreen) {
    setTimeout(() => {
        bootScreen.style.opacity = '0';
        bootScreen.style.transition = 'opacity 0.5s ease-out';
        setTimeout(() => bootScreen.remove(), 500);
    }, 300);
}

ReactDOM.createRoot(document.getElementById('root')!).render(
    <React.StrictMode>
        <MqttProvider>
            <App />
        </MqttProvider>
    </React.StrictMode>,
)
