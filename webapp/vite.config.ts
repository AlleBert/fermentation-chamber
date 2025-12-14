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
        }),
    ],
    build: {
        outDir: 'dist',
        assetsDir: 'assets',
        minify: 'terser',
        terserOptions: {
            compress: {
                drop_console: true,
            },
        },
        rollupOptions: {
            output: {
                manualChunks: {
                    'vendor-react': ['react', 'react-dom'],
                    'vendor-recharts': ['recharts'],
                },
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
