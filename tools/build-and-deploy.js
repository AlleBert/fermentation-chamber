// Build and Deploy Script
// Builds the webapp and copies files to firmware/data directory

const fs = require('fs');
const path = require('path');
const { execSync } = require('child_process');

const WEBAPP_DIR = path.join(__dirname, '../webapp');
const DIST_DIR = path.join(WEBAPP_DIR, 'dist');
const FIRMWARE_DATA_DIR = path.join(__dirname, '../firmware/data');

console.log('🚀 Fermentation Chamber - Build & Deploy Script\n');

// Step 1: Build the webapp
console.log('Step 1/3: Building webapp...');
try {
    execSync('npm run build', { cwd: WEBAPP_DIR, stdio: 'inherit' });
    console.log('✅ Webapp built successfully\n');
} catch (error) {
    console.error('❌ Build failed:', error.message);
    process.exit(1);
}

// Step 2: Clean firmware data directory
console.log('Step 2/3: Cleaning firmware data directory...');
if (fs.existsSync(FIRMWARE_DATA_DIR)) {
    fs.rmSync(FIRMWARE_DATA_DIR, { recursive: true, force: true });
}
fs.mkdirSync(FIRMWARE_DATA_DIR, { recursive: true });
console.log('✅ Directory cleaned\n');

// Step 3: Copy dist files to firmware/data
console.log('Step 3/3: Copying files to firmware/data...');
try {
    copyRecursive(DIST_DIR, FIRMWARE_DATA_DIR);
    console.log('✅ Files copied successfully\n');
    console.log('ℹ️  NOTA: Il tool è impostato per copiare SOLO i file .gz nella cartella data.');
    console.log('   Per copiare tutti i file, modifica la funzione copyRecursive in tools/build-and-deploy.js');
    console.log('   rimuovendo il filtro "entry.name.endsWith(\'.gz\')".\n');
} catch (error) {
    console.error('❌ Copy failed:', error.message);
    process.exit(1);
}

// Display summary
console.log('========================================');
console.log('✅ Build and Deploy Complete!');
console.log('========================================');
console.log('Next steps:');
console.log('1. Upload filesystem to ESP32:');
console.log('   cd ../firmware; pio run --target uploadfs');
console.log('2. Upload firmware to ESP32:');
console.log('   cd ../firmware; pio run --target upload');
console.log('========================================\n');

// Helper function to copy directory recursively
function copyRecursive(src, dest) {
    const entries = fs.readdirSync(src, { withFileTypes: true });

    for (const entry of entries) {
        const srcPath = path.join(src, entry.name);
        const destPath = path.join(dest, entry.name);

        if (entry.isDirectory()) {
            fs.mkdirSync(destPath, { recursive: true });
            copyRecursive(srcPath, destPath);
        } else if (entry.name.endsWith('.gz') || entry.name === 'favicon.ico') { // <--- CANCELLA QUESTA RIGA PER COPIARE TUTTI I FILE
            fs.copyFileSync(srcPath, destPath);
            console.log(`  📄 ${entry.name}`);
        } // <--- E CANCELLA QUESTA CHIUSURA SE VUOI TORNARE ALLA COPIA TOTALE
    }
}
