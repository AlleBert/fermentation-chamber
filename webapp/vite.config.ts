import { defineConfig, type Plugin } from 'vite'
import react from '@vitejs/plugin-react'
import viteCompression from 'vite-plugin-compression'

// In dev there is no build manifest, so the boot shell (which loads the app
// bundle via /.vite/manifest.json) fails. Swap it for the module entry so the
// Vite dev server serves the app directly; production keeps the boot shell.
function devEntry(): Plugin {
    return {
        name: 'dev-entry',
        transformIndexHtml(html, ctx) {
            if (!ctx.server) return html
            return html.replace(
                '<script src="/boot.js"></script>',
                '<script type="module" src="/src/index.tsx"></script>'
            )
        },
    }
}

// https://vitejs.dev/config/
export default defineConfig({
    plugins: [
        devEntry(),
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
        manifest: true,
        rollupOptions: {
            input: {
                index: './index.html',
                main: './src/index.tsx'
            },
            output: {
                // Rimuoviamo manualChunks per avere un unico bundle app.js 
                // Questo riduce il numero di richieste HTTP all'ESP32
                manualChunks: undefined,
                entryFileNames: 'assets/[name]-[hash].js',
                chunkFileNames: 'assets/[name]-[hash].js',
                assetFileNames: 'assets/[name]-[hash].[ext]'
            },
        },
        chunkSizeWarningLimit: 1000,
        modulePreload: false,
    },
    server: {
        port: 3000,
        proxy: {
            '/api': {
                target: process.env.VITE_API_TARGET || 'http://192.168.1.18',
                changeOrigin: true,
            },
            '/ws': {
                target: process.env.VITE_API_TARGET || 'http://192.168.1.18',
                ws: true,
            },
        },
    },
})
