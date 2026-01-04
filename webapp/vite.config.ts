import { defineConfig } from 'vite'
import react from '@vitejs/plugin-react'
import viteCompression from 'vite-plugin-compression'

// https://vitejs.dev/config/
export default defineConfig({
    plugins: [
        react(),
        viteCompression({
            algorithm: 'gzip',
            ext: '.gz',
            deleteOriginFile: false,
            threshold: 512,
            filter: /\.(js|mjs|json|css|html|svg)$/i
        })
    ],
    build: {
        outDir: 'dist',
        assetsDir: 'assets',
        minify: 'esbuild',
        rollupOptions: {
            output: {
                manualChunks: (id) => 'app', // MERGE EVERYTHING into one file
            },
        },
        chunkSizeWarningLimit: 500,
    },
    server: {
        port: 3000,
        proxy: {
            '/api': {
                target: 'http://192.168.1.100', // Change to your ESP32 IP
                changeOrigin: true,
            },
            '/ws': {
                target: 'ws://192.168.1.100', // Change to your ESP32 IP
                ws: true,
            },
        },
    },
})
