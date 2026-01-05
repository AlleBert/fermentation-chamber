// vite.config.ts
import { defineConfig } from "file:///C:/Users/aless/Downloads/fermentation-chamber/webapp/node_modules/vite/dist/node/index.js";
import react from "file:///C:/Users/aless/Downloads/fermentation-chamber/webapp/node_modules/@vitejs/plugin-react/dist/index.js";
import viteCompression from "file:///C:/Users/aless/Downloads/fermentation-chamber/webapp/node_modules/vite-plugin-compression/dist/index.mjs";
var vite_config_default = defineConfig({
  plugins: [
    react(),
    viteCompression({
      algorithm: "gzip",
      ext: ".gz",
      deleteOriginFile: false,
      threshold: 512,
      filter: /\.(js|mjs|json|css|html|svg)$/i
    })
  ],
  build: {
    outDir: "dist",
    assetsDir: "assets",
    minify: "esbuild",
    rollupOptions: {
      output: {
        manualChunks: (id) => "app"
        // MERGE EVERYTHING into one file
      }
    },
    chunkSizeWarningLimit: 500
  },
  server: {
    port: 3e3,
    proxy: {
      "/api": {
        target: "http://192.168.1.100",
        // Change to your ESP32 IP
        changeOrigin: true
      },
      "/ws": {
        target: "ws://192.168.1.100",
        // Change to your ESP32 IP
        ws: true
      }
    }
  }
});
export {
  vite_config_default as default
};
//# sourceMappingURL=data:application/json;base64,ewogICJ2ZXJzaW9uIjogMywKICAic291cmNlcyI6IFsidml0ZS5jb25maWcudHMiXSwKICAic291cmNlc0NvbnRlbnQiOiBbImNvbnN0IF9fdml0ZV9pbmplY3RlZF9vcmlnaW5hbF9kaXJuYW1lID0gXCJDOlxcXFxVc2Vyc1xcXFxhbGVzc1xcXFxEb3dubG9hZHNcXFxcZmVybWVudGF0aW9uLWNoYW1iZXJcXFxcd2ViYXBwXCI7Y29uc3QgX192aXRlX2luamVjdGVkX29yaWdpbmFsX2ZpbGVuYW1lID0gXCJDOlxcXFxVc2Vyc1xcXFxhbGVzc1xcXFxEb3dubG9hZHNcXFxcZmVybWVudGF0aW9uLWNoYW1iZXJcXFxcd2ViYXBwXFxcXHZpdGUuY29uZmlnLnRzXCI7Y29uc3QgX192aXRlX2luamVjdGVkX29yaWdpbmFsX2ltcG9ydF9tZXRhX3VybCA9IFwiZmlsZTovLy9DOi9Vc2Vycy9hbGVzcy9Eb3dubG9hZHMvZmVybWVudGF0aW9uLWNoYW1iZXIvd2ViYXBwL3ZpdGUuY29uZmlnLnRzXCI7aW1wb3J0IHsgZGVmaW5lQ29uZmlnIH0gZnJvbSAndml0ZSdcclxuaW1wb3J0IHJlYWN0IGZyb20gJ0B2aXRlanMvcGx1Z2luLXJlYWN0J1xyXG5pbXBvcnQgdml0ZUNvbXByZXNzaW9uIGZyb20gJ3ZpdGUtcGx1Z2luLWNvbXByZXNzaW9uJ1xyXG5cclxuLy8gaHR0cHM6Ly92aXRlanMuZGV2L2NvbmZpZy9cclxuZXhwb3J0IGRlZmF1bHQgZGVmaW5lQ29uZmlnKHtcclxuICAgIHBsdWdpbnM6IFtcclxuICAgICAgICByZWFjdCgpLFxyXG4gICAgICAgIHZpdGVDb21wcmVzc2lvbih7XHJcbiAgICAgICAgICAgIGFsZ29yaXRobTogJ2d6aXAnLFxyXG4gICAgICAgICAgICBleHQ6ICcuZ3onLFxyXG4gICAgICAgICAgICBkZWxldGVPcmlnaW5GaWxlOiBmYWxzZSxcclxuICAgICAgICAgICAgdGhyZXNob2xkOiA1MTIsXHJcbiAgICAgICAgICAgIGZpbHRlcjogL1xcLihqc3xtanN8anNvbnxjc3N8aHRtbHxzdmcpJC9pXHJcbiAgICAgICAgfSlcclxuICAgIF0sXHJcbiAgICBidWlsZDoge1xyXG4gICAgICAgIG91dERpcjogJ2Rpc3QnLFxyXG4gICAgICAgIGFzc2V0c0RpcjogJ2Fzc2V0cycsXHJcbiAgICAgICAgbWluaWZ5OiAnZXNidWlsZCcsXHJcbiAgICAgICAgcm9sbHVwT3B0aW9uczoge1xyXG4gICAgICAgICAgICBvdXRwdXQ6IHtcclxuICAgICAgICAgICAgICAgIG1hbnVhbENodW5rczogKGlkKSA9PiAnYXBwJywgLy8gTUVSR0UgRVZFUllUSElORyBpbnRvIG9uZSBmaWxlXHJcbiAgICAgICAgICAgIH0sXHJcbiAgICAgICAgfSxcclxuICAgICAgICBjaHVua1NpemVXYXJuaW5nTGltaXQ6IDUwMCxcclxuICAgIH0sXHJcbiAgICBzZXJ2ZXI6IHtcclxuICAgICAgICBwb3J0OiAzMDAwLFxyXG4gICAgICAgIHByb3h5OiB7XHJcbiAgICAgICAgICAgICcvYXBpJzoge1xyXG4gICAgICAgICAgICAgICAgdGFyZ2V0OiAnaHR0cDovLzE5Mi4xNjguMS4xMDAnLCAvLyBDaGFuZ2UgdG8geW91ciBFU1AzMiBJUFxyXG4gICAgICAgICAgICAgICAgY2hhbmdlT3JpZ2luOiB0cnVlLFxyXG4gICAgICAgICAgICB9LFxyXG4gICAgICAgICAgICAnL3dzJzoge1xyXG4gICAgICAgICAgICAgICAgdGFyZ2V0OiAnd3M6Ly8xOTIuMTY4LjEuMTAwJywgLy8gQ2hhbmdlIHRvIHlvdXIgRVNQMzIgSVBcclxuICAgICAgICAgICAgICAgIHdzOiB0cnVlLFxyXG4gICAgICAgICAgICB9LFxyXG4gICAgICAgIH0sXHJcbiAgICB9LFxyXG59KVxyXG4iXSwKICAibWFwcGluZ3MiOiAiO0FBQTBWLFNBQVMsb0JBQW9CO0FBQ3ZYLE9BQU8sV0FBVztBQUNsQixPQUFPLHFCQUFxQjtBQUc1QixJQUFPLHNCQUFRLGFBQWE7QUFBQSxFQUN4QixTQUFTO0FBQUEsSUFDTCxNQUFNO0FBQUEsSUFDTixnQkFBZ0I7QUFBQSxNQUNaLFdBQVc7QUFBQSxNQUNYLEtBQUs7QUFBQSxNQUNMLGtCQUFrQjtBQUFBLE1BQ2xCLFdBQVc7QUFBQSxNQUNYLFFBQVE7QUFBQSxJQUNaLENBQUM7QUFBQSxFQUNMO0FBQUEsRUFDQSxPQUFPO0FBQUEsSUFDSCxRQUFRO0FBQUEsSUFDUixXQUFXO0FBQUEsSUFDWCxRQUFRO0FBQUEsSUFDUixlQUFlO0FBQUEsTUFDWCxRQUFRO0FBQUEsUUFDSixjQUFjLENBQUMsT0FBTztBQUFBO0FBQUEsTUFDMUI7QUFBQSxJQUNKO0FBQUEsSUFDQSx1QkFBdUI7QUFBQSxFQUMzQjtBQUFBLEVBQ0EsUUFBUTtBQUFBLElBQ0osTUFBTTtBQUFBLElBQ04sT0FBTztBQUFBLE1BQ0gsUUFBUTtBQUFBLFFBQ0osUUFBUTtBQUFBO0FBQUEsUUFDUixjQUFjO0FBQUEsTUFDbEI7QUFBQSxNQUNBLE9BQU87QUFBQSxRQUNILFFBQVE7QUFBQTtBQUFBLFFBQ1IsSUFBSTtBQUFBLE1BQ1I7QUFBQSxJQUNKO0FBQUEsRUFDSjtBQUNKLENBQUM7IiwKICAibmFtZXMiOiBbXQp9Cg==
