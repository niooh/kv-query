import { parseKVText } from './kvFormat.ts';
import { KV_DATA } from '../../data/raw.js';

/**
 * Data center:
 * - Persists rawEntryText (raw entry text) and freqMap (click frequency)
 * - Maintains the entries array and search index as in-memory caches
 * - Rebuilds caches immediately after any data change
 */

const RAW_KEY = 'kv_raw';    // localStorage key for the raw entry text
const FREQ_KEY = 'kv_freq';  // localStorage key for the frequency map

// Persisted data
let rawEntryText = '';  // full text before the `---` separator in the editor
let freqMap: Record<string, number> = {}; // key -> click count

// In-memory caches (not persisted)
let entries: { k: string; v: string }[] = [];  // parsed entries { k: tags, v: value }
let cachedIndex: { m: Record<string, number[]>; k: string[] } | null = null; // search index: m = keyword map, k = sorted keywords

/**
 * Build the default raw text (used on first run).
 * Converts the flat KV_DATA array into `"key" value` formatted text.
 */
function defaultRawText(): string {
  const lines: string[] = [];
  for (let i = 0; i < KV_DATA.length; i += 2) {
    const k = KV_DATA[i];
    const v = KV_DATA[i + 1];
    // stringify the key so embedded \n cannot break the format
    if (v.includes('\n')) {
      // choose a fence longer than any backtick run inside the value
      const runs = v.match(/`+/g) || [];
      const longest = runs.reduce((max, s) => Math.max(max, s.length), 0);
      const fence = '`'.repeat(longest + 1);
      lines.push(`${JSON.stringify(k)} ${fence}\n${v}\n${fence}`);
    } else {
      lines.push(`${JSON.stringify(k)} ${v}`);
    }
  }
  return lines.join('\n');
}

/**
 * Rebuild entries and the search index from the raw text.
 * Called after every edit, import, or initialization to keep caches in sync.
 */
function rebuildEntries(): void {
  // Parse the raw text; only the tags are needed here
  const parsed = parseKVText(rawEntryText);
  entries = parsed.tags.map(t => ({ k: t.k, v: t.v }));

  // Build the inverted index: keyword -> list of entry ids containing it
  const keywordMap: Record<string, number[]> = Object.create(null);
  entries.forEach(({ k }, id) => {
    // tags are strictly separated by " | "
    k.split(' | ').forEach(tag => {
      if (!keywordMap[tag]) keywordMap[tag] = [];
      keywordMap[tag].push(id);
    });
  });

  // Sort each id list (speeds up later intersection/union operations)
  for (const tag in keywordMap) {
    keywordMap[tag].sort((a, b) => a - b);
  }

  // Update the cache
  const sortedKeywords = Object.keys(keywordMap).sort();
  cachedIndex = { m: keywordMap, k: sortedKeywords };
}

// Initialize the data module
export function load(): void {
  try {
    rawEntryText = localStorage.getItem(RAW_KEY) ?? '';
    freqMap = JSON.parse(localStorage.getItem(FREQ_KEY) || '{}');
    if (!rawEntryText) { // first run: fill with default data
      rawEntryText = defaultRawText();
      freqMap = {};
    }
  } catch {
    // fall back to defaults
    rawEntryText = defaultRawText();
    freqMap = {};
  }
  // Always rebuild caches at the end
  rebuildEntries();
}

/**
 * Persist the current raw text and frequency map.
 */
export function save(): void {
  localStorage.setItem(RAW_KEY, rawEntryText);
  localStorage.setItem(FREQ_KEY, JSON.stringify(freqMap));
}

// Accessors

/** Return the current raw entry text (used for editing/exporting) */
export function getRawEntries(): string {
  return rawEntryText;
}

/**
 * Set a new raw entry text (called after editing or importing).
 * Immediately rebuilds entries and the index, then persists.
 */
export function setRawEntries(text: string): void {
  rawEntryText = text;
  rebuildEntries();  // parse + rebuild index immediately
  save();
}

/** Return all current entries (array of structs) */
export function getEntries(): { k: string; v: string }[] {
  return entries;
}

/** Return the current frequency map */
export function getFreqMap(): Record<string, number> {
  return freqMap;
}

/**
 * Increment the click frequency of an entry.
 * Frequency changes are persisted immediately and do not affect the index.
 */
export function addFreq(key: string): void {
  freqMap[key] = (freqMap[key] || 0) + 1;
  save();
}

/**
 * Merge external frequency data.
 * - New frequencies overwrite existing keys and are persisted
 * - Frequencies for keys that no longer exist are removed
 */
export function mergeFreq(newFreq: Record<string, number>): void {
  // Merge everything first
  Object.assign(freqMap, newFreq);
  // Then drop keys that no longer exist in entries
  const validKeys = new Set(getEntries().map(e => e.k));
  for (const key of Object.keys(freqMap)) {
    if (!validKeys.has(key)) delete freqMap[key];
  }
  save();
}

/**
 * Return the cached search index, shaped as { m, k }.
 * m: keyword -> entry id list
 * k: sorted keyword list
 */
export function getIndex(): { m: Record<string, number[]>; k: string[] } | null {
  return cachedIndex;
}
