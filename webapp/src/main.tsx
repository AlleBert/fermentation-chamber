// Main Entry Point
// Renders the React app

import React from 'react'
import ReactDOM from 'react-dom/client'
import App from './App.tsx'
import { MqttProvider } from './context/MqttContext'

ReactDOM.createRoot(document.getElementById('root')!).render(
    <React.StrictMode>
        <MqttProvider>
            <App />
        </MqttProvider>
    </React.StrictMode>,
)
