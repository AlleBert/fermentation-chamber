// Build and Deploy Script
// Builds the webapp and copies files to firmware/data directory

const fs = require('fs');
const path = require('path');
const { execSync } = require('child_process');

const WEBAPP_DIR = path.join(__dirname, '../webapp');
const DIST_DIR = path.join(WEBAPP_DIR, 'dist');
const FIRMWARE_DATA_DIR = path.join(__dirname, '../firmware/data');
const PARTITIONS_CSV = path.join(__dirname, '../firmware/partitions_ota.csv');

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
    const totalSize = copyRecursive(DIST_DIR, FIRMWARE_DATA_DIR);
    const partitionSize = getPartitionSize('spiffs');

    console.log('✅ Files copied successfully\n');
    console.log('📊 Filesystem Usage Summary:');
    console.log(`   - Used Space:  ${(totalSize / 1024).toFixed(2)} KB`);

    if (partitionSize > 0) {
        const percent = ((totalSize / partitionSize) * 100).toFixed(1);
        console.log(`   - Total Space: ${(partitionSize / 1024).toFixed(2)} KB (from partitions_ota.csv)`);
        console.log(`   - Efficiency:  ${percent}% used`);

        if (totalSize > partitionSize) {
            console.log('   ⚠️  WARNING: Files exceed partition size!');
        } else {
            console.log(`   - Remaining:   ${((partitionSize - totalSize) / 1024).toFixed(2)} KB free`);
        }
    } else {
        console.log('   ⚠️  Could not find spiffs partition size in CSV.');
    }

    console.log('\nℹ️  NOTA: Il tool è impostato per copiare SOLO i file .gz nella cartella data.');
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
    let totalSize = 0;

    for (const entry of entries) {
        const srcPath = path.join(src, entry.name);
        const destPath = path.join(dest, entry.name);

        if (entry.isDirectory()) {
            fs.mkdirSync(destPath, { recursive: true });
            totalSize += copyRecursive(srcPath, destPath);
        } else if (entry.name.endsWith('.gz') || entry.name === 'favicon.ico') { // <--- CANCELLA QUESTA RIGA PER COPIARE TUTTI I FILE
            fs.copyFileSync(srcPath, destPath);
            const stats = fs.statSync(srcPath);
            totalSize += stats.size;
            console.log(`  📄 ${entry.name.padEnd(30)} (${(stats.size / 1024).toFixed(2)} KB)`);
        } // <--- E CANCELLA QUESTA CHIUSURA SE VUOI TORNARE ALLA COPIA TOTALE
    }
    return totalSize;
}

// Helper function to parse partition table
function getPartitionSize(name) {
    if (!fs.existsSync(PARTITIONS_CSV)) return 0;

    const content = fs.readFileSync(PARTITIONS_CSV, 'utf8');
    const lines = content.split('\n');

    for (const line of lines) {
        if (line.trim().startsWith('#') || !line.includes(name)) continue;

        const parts = line.split(',').map(p => p.trim());
        if (parts[0] === name) {
            const sizeStr = parts[4];
            if (sizeStr.startsWith('0x')) {
                return parseInt(sizeStr, 16);
            }
            return parseInt(sizeStr, 10);
        }
    }
    return 0;
}
