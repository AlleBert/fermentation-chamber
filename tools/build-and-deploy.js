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

// Step 1: Generate firmware secrets from .env
const ENV_FILE = path.join(__dirname, '..', '.env');
console.log('Step 1/4: Generating firmware secrets...');
if (fs.existsSync(ENV_FILE)) {
    try {
        execSync('node tools/gen-secrets.js', { cwd: path.join(__dirname, '..'), stdio: 'inherit' });
        console.log('✅ Secrets generated from .env\n');
    } catch (error) {
        console.error('❌ Secret generation failed. Fix .env and run again.');
        process.exit(1);
    }
} else {
    console.log('ℹ️  No .env found: firmware/include/secrets.h is used as-is.');
    console.log('   cp .env.example .env to keep credentials in one place.\n');
}

// Step 2: Build the webapp
console.log('Step 2/4: Building webapp...');
try {
    execSync('npm run build', { cwd: WEBAPP_DIR, stdio: 'inherit' });
    console.log('✅ Webapp built successfully\n');
} catch (error) {
    console.error('❌ Build failed:', error.message);
    process.exit(1);
}

// Step 3: Clean firmware data directory
console.log('Step 3/4: Cleaning firmware data directory...');
if (fs.existsSync(FIRMWARE_DATA_DIR)) {
    fs.rmSync(FIRMWARE_DATA_DIR, { recursive: true, force: true });
}
fs.mkdirSync(FIRMWARE_DATA_DIR, { recursive: true });
console.log('✅ Directory cleaned\n');

// Step 4: Copy dist files to firmware/data
console.log('Step 4/4: Copying files to firmware/data...');
try {
    let totalSize = 0;

    // First, copy boot.js from webapp/public (pure JS, NOT the .gz from dist)
    const bootJsSrc = path.join(WEBAPP_DIR, 'public', 'boot.js');
    const bootJsDest = path.join(FIRMWARE_DATA_DIR, 'boot.js');
    if (fs.existsSync(bootJsSrc)) {
        fs.copyFileSync(bootJsSrc, bootJsDest);
        const bootStats = fs.statSync(bootJsSrc);
        totalSize += bootStats.size;
        console.log(`  📄 boot.js (uncompiled)           (${(bootStats.size / 1024).toFixed(2)} KB)`);
    }

    // Then copy all other files from dist (excluding boot.js.gz to avoid duplication)
    totalSize += copyRecursive(DIST_DIR, FIRMWARE_DATA_DIR, true);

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

    console.log('\nℹ️  NOTA: Il tool copia boot.js non compilato da public/ e i file .gz da dist/');
    console.log('   Per copiare anche i file non compressi, modifica la funzione copyRecursive.\n');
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
console.log('   cd ../firmware; pio run -e esp32dev -t uploadfs');
console.log('2. Upload firmware to ESP32:');
console.log('   cd ../firmware; pio run -e esp32dev -t upload');
console.log('========================================\n');

// Helper function to copy directory recursively
function copyRecursive(src, dest, skipBootJs = false) {
    const entries = fs.readdirSync(src, { withFileTypes: true });
    let totalSize = 0;

    for (const entry of entries) {
        const srcPath = path.join(src, entry.name);
        const destPath = path.join(dest, entry.name);

        // Skip boot.js.gz to avoid duplication (we copy uncompressed boot.js from public/)
        if (skipBootJs && entry.name === 'boot.js.gz') {
            console.log(`  ⏭️  ${entry.name.padEnd(30)} (skipped - using uncompressed from public/)`);
            continue;
        }

        if (entry.isDirectory()) {
            // Include .vite directory (for manifest)
            if (entry.name === '.vite' || !entry.name.startsWith('.')) {
                fs.mkdirSync(destPath, { recursive: true });
                totalSize += copyRecursive(srcPath, destPath, skipBootJs);
            }
        } else if (entry.name.endsWith('.gz') || entry.name === 'favicon.ico' ||
            entry.name === 'boot.js' || entry.name === 'manifest.json' ||
            entry.name.endsWith('.svg')) {
            const stats = fs.statSync(srcPath);

            // Validation for critical files
            if ((entry.name.endsWith('.gz') || entry.name.endsWith('.json')) && stats.size === 0) {
                console.error(`  ❌ ERROR: ${entry.name} is empty! Build might be corrupt.`);
                process.exit(1);
            }

            fs.copyFileSync(srcPath, destPath);
            totalSize += stats.size;
            console.log(`  📄 ${entry.name.padEnd(30)} (${(stats.size / 1024).toFixed(2)} KB)`);
        }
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
