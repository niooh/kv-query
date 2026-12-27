import fs from 'fs';
import path from 'path';
import { fileURLToPath } from 'url';
import { KV_DATA } from '../src/web/data/raw.js';

// Demonstrates how the index cache is built for the web UI.

// Build the AoS entry array and the inverted index.
const entries = []; // { k, v }[]
for (let i = 0; i < KV_DATA.length; i += 2) {
  entries.push({
    k: KV_DATA[i],      // tag string separated by " | "
    v: KV_DATA[i + 1],  // corresponding value
  });
}

// Build the inverted index.
const keywordMap = Object.create(null);
entries.forEach(({ k }, id) => {
  k.split(' | ').forEach(tag => {
    if (!keywordMap[tag]) keywordMap[tag] = [];
    keywordMap[tag].push(id);
  });
});
for (const tag in keywordMap) {
  keywordMap[tag].sort((a, b) => a - b);
}
const sortedKeywords = Object.keys(keywordMap).sort();

// Assemble the index object.
const INDEX = {
  m: keywordMap,      // keyword -> entry id array
  k: sortedKeywords,  // sorted keyword list
};

// Generate the output file content.
const content = `// Auto-generated at ${new Date().toISOString()}
export const ENTRIES = ${JSON.stringify(entries, null, 2)};

export const INDEX = ${JSON.stringify(INDEX, null, 2)};
`;

const outputPath = path.resolve('src/web/data/index.js');
fs.writeFileSync(outputPath, content, 'utf-8');
console.log(`✓ Cache built: ${outputPath}`);
console.log(`  Entries: ${entries.length}, Keywords: ${sortedKeywords.length}`);
