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
      deleteOriginFile: true,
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
//# sourceMappingURL=data:application/json;base64,ewogICJ2ZXJzaW9uIjogMywKICAic291cmNlcyI6IFsidml0ZS5jb25maWcudHMiXSwKICAic291cmNlc0NvbnRlbnQiOiBbImNvbnN0IF9fdml0ZV9pbmplY3RlZF9vcmlnaW5hbF9kaXJuYW1lID0gXCJDOlxcXFxVc2Vyc1xcXFxhbGVzc1xcXFxEb3dubG9hZHNcXFxcZmVybWVudGF0aW9uLWNoYW1iZXJcXFxcd2ViYXBwXCI7Y29uc3QgX192aXRlX2luamVjdGVkX29yaWdpbmFsX2ZpbGVuYW1lID0gXCJDOlxcXFxVc2Vyc1xcXFxhbGVzc1xcXFxEb3dubG9hZHNcXFxcZmVybWVudGF0aW9uLWNoYW1iZXJcXFxcd2ViYXBwXFxcXHZpdGUuY29uZmlnLnRzXCI7Y29uc3QgX192aXRlX2luamVjdGVkX29yaWdpbmFsX2ltcG9ydF9tZXRhX3VybCA9IFwiZmlsZTovLy9DOi9Vc2Vycy9hbGVzcy9Eb3dubG9hZHMvZmVybWVudGF0aW9uLWNoYW1iZXIvd2ViYXBwL3ZpdGUuY29uZmlnLnRzXCI7aW1wb3J0IHsgZGVmaW5lQ29uZmlnIH0gZnJvbSAndml0ZSdcclxuaW1wb3J0IHJlYWN0IGZyb20gJ0B2aXRlanMvcGx1Z2luLXJlYWN0J1xyXG5pbXBvcnQgdml0ZUNvbXByZXNzaW9uIGZyb20gJ3ZpdGUtcGx1Z2luLWNvbXByZXNzaW9uJ1xyXG5cclxuLy8gaHR0cHM6Ly92aXRlanMuZGV2L2NvbmZpZy9cclxuZXhwb3J0IGRlZmF1bHQgZGVmaW5lQ29uZmlnKHtcclxuICAgIHBsdWdpbnM6IFtcclxuICAgICAgICByZWFjdCgpLFxyXG4gICAgICAgIHZpdGVDb21wcmVzc2lvbih7XHJcbiAgICAgICAgICAgIGFsZ29yaXRobTogJ2d6aXAnLFxyXG4gICAgICAgICAgICBleHQ6ICcuZ3onLFxyXG4gICAgICAgICAgICBkZWxldGVPcmlnaW5GaWxlOiB0cnVlLFxyXG4gICAgICAgICAgICB0aHJlc2hvbGQ6IDUxMixcclxuICAgICAgICAgICAgZmlsdGVyOiAvXFwuKGpzfG1qc3xqc29ufGNzc3xodG1sfHN2ZykkL2lcclxuICAgICAgICB9KVxyXG4gICAgXSxcclxuICAgIGJ1aWxkOiB7XHJcbiAgICAgICAgb3V0RGlyOiAnZGlzdCcsXHJcbiAgICAgICAgYXNzZXRzRGlyOiAnYXNzZXRzJyxcclxuICAgICAgICBtaW5pZnk6ICdlc2J1aWxkJyxcclxuICAgICAgICByb2xsdXBPcHRpb25zOiB7XHJcbiAgICAgICAgICAgIG91dHB1dDoge1xyXG4gICAgICAgICAgICAgICAgbWFudWFsQ2h1bmtzOiAoaWQpID0+ICdhcHAnLCAvLyBNRVJHRSBFVkVSWVRISU5HIGludG8gb25lIGZpbGVcclxuICAgICAgICAgICAgfSxcclxuICAgICAgICB9LFxyXG4gICAgICAgIGNodW5rU2l6ZVdhcm5pbmdMaW1pdDogNTAwLFxyXG4gICAgfSxcclxuICAgIHNlcnZlcjoge1xyXG4gICAgICAgIHBvcnQ6IDMwMDAsXHJcbiAgICAgICAgcHJveHk6IHtcclxuICAgICAgICAgICAgJy9hcGknOiB7XHJcbiAgICAgICAgICAgICAgICB0YXJnZXQ6ICdodHRwOi8vMTkyLjE2OC4xLjEwMCcsIC8vIENoYW5nZSB0byB5b3VyIEVTUDMyIElQXHJcbiAgICAgICAgICAgICAgICBjaGFuZ2VPcmlnaW46IHRydWUsXHJcbiAgICAgICAgICAgIH0sXHJcbiAgICAgICAgICAgICcvd3MnOiB7XHJcbiAgICAgICAgICAgICAgICB0YXJnZXQ6ICd3czovLzE5Mi4xNjguMS4xMDAnLCAvLyBDaGFuZ2UgdG8geW91ciBFU1AzMiBJUFxyXG4gICAgICAgICAgICAgICAgd3M6IHRydWUsXHJcbiAgICAgICAgICAgIH0sXHJcbiAgICAgICAgfSxcclxuICAgIH0sXHJcbn0pXHJcbiJdLAogICJtYXBwaW5ncyI6ICI7QUFBMFYsU0FBUyxvQkFBb0I7QUFDdlgsT0FBTyxXQUFXO0FBQ2xCLE9BQU8scUJBQXFCO0FBRzVCLElBQU8sc0JBQVEsYUFBYTtBQUFBLEVBQ3hCLFNBQVM7QUFBQSxJQUNMLE1BQU07QUFBQSxJQUNOLGdCQUFnQjtBQUFBLE1BQ1osV0FBVztBQUFBLE1BQ1gsS0FBSztBQUFBLE1BQ0wsa0JBQWtCO0FBQUEsTUFDbEIsV0FBVztBQUFBLE1BQ1gsUUFBUTtBQUFBLElBQ1osQ0FBQztBQUFBLEVBQ0w7QUFBQSxFQUNBLE9BQU87QUFBQSxJQUNILFFBQVE7QUFBQSxJQUNSLFdBQVc7QUFBQSxJQUNYLFFBQVE7QUFBQSxJQUNSLGVBQWU7QUFBQSxNQUNYLFFBQVE7QUFBQSxRQUNKLGNBQWMsQ0FBQyxPQUFPO0FBQUE7QUFBQSxNQUMxQjtBQUFBLElBQ0o7QUFBQSxJQUNBLHVCQUF1QjtBQUFBLEVBQzNCO0FBQUEsRUFDQSxRQUFRO0FBQUEsSUFDSixNQUFNO0FBQUEsSUFDTixPQUFPO0FBQUEsTUFDSCxRQUFRO0FBQUEsUUFDSixRQUFRO0FBQUE7QUFBQSxRQUNSLGNBQWM7QUFBQSxNQUNsQjtBQUFBLE1BQ0EsT0FBTztBQUFBLFFBQ0gsUUFBUTtBQUFBO0FBQUEsUUFDUixJQUFJO0FBQUEsTUFDUjtBQUFBLElBQ0o7QUFBQSxFQUNKO0FBQ0osQ0FBQzsiLAogICJuYW1lcyI6IFtdCn0K
