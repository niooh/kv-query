/**
 * Parser and serializer for the custom key-value text format (`"key" value`).
 * Used by the edit, import, and export operations.
 *
 * Format conventions:
 * - The tag section consists of entries; each entry is either:
 *     "key" value        single-line value
 *     "key" `            start of a multiline value (n backticks)
 *     multiline content...
 *     ```                end of the multiline value (>= n backticks, alone on a line)
 * - Lines starting with // are treated as comments (ignored)
 * - Fully empty lines are ignored
 * - The tag section and the frequency section are separated by the last `\n---`
 * - Each frequency line is `"key" number`, where number is a positive integer
 * - No line is trimmed; whitespace is preserved as-is
 */

// Type definitions

/** Return value of parseKVText (tag section only) */
export interface ParsedKVText {
  tags: { k: string; v: string }[]; // a key-value entry
  invalidLines: string[];
}

/** Return value of parseFullText (full text) */
export interface ParsedFullText {
  entryText: string;
  freqs: Record<string, number>;
  invalidLines: string[];
}

// Internal constants
const ESCAPE_CHARS: Record<string, string> = {
  '&': '&amp;',
  '<': '&lt;',
  '>': '&gt;',
  '"': '&quot;',
};

// Utilities

/** Escape HTML special characters */
export const escapeHTML = (str: string): string =>
  str.replace(/[&<>"]/g, (char) => ESCAPE_CHARS[char]);

/**
 * Escape backslashes and double quotes inside a key so that wrapping it in
 * double quotes never breaks the boundary. Minimal escaping, reversible
 * together with parseKVLine.
 */
export function escapeKVKey(key: string): string {
  return key.replace(/\\/g, '\\\\').replace(/"/g, '\\"');
}

// Parsing core

/**
 * Parse a single `"key" value` line (single-line value format).
 * Requirements:
 * - The line must start with a double quote
 * - Escapes inside the key are resolved correctly
 * - The closing quote must be followed by **exactly one space** as the separator
 * - Everything after that space (including trailing spaces) is kept verbatim
 */
function parseKVLine(line: string): { k: string; v: string } | null {
  if (line[0] !== '"') return null;

  let i = 1;
  let k = '';
  let escaped = false;

  for (; i < line.length; i++) {
    const c = line[i];
    if (escaped) {
      k += c;
      escaped = false;
      continue;
    }
    if (c === '\\') {
      escaped = true;
      continue;
    }
    if (c === '"') {
      i++; // skip the closing quote
      break;
    }
    k += c;
  }

  // A space must follow the closing quote, otherwise the format is invalid
  if (line[i] !== ' ') return null;

  // The value starts after that space; keep every character
  return { k, v: line.slice(i + 1) };
}

/**
 * Parse the tag section text (without the `---` frequency separator).
 * Supports:
 * - "key" value        single-line entry
 * - "key" ` … `        multiline entry (variable-length fence)
 * - // comments
 * - empty lines (ignored)
 *
 * Fence rules (Markdown-like):
 * - The opening marker is a run of backticks; its length is n
 * - The closing marker is a line containing only backticks, length >= n
 * - Backtick runs shorter than n inside the content never close the block
 *
 * Note: the multiline check must run before the single-line check,
 * otherwise `"key" ` would be parsed as a single-line value.
 */
export function parseKVText(text: string): ParsedKVText {
  const tags: { k: string; v: string }[] = [];
  const invalidLines: string[] = [];
  let multiline: { k: string; lines: string[]; fence: number } | null = null;

  for (const [idx, rawLine] of text.split('\n').entries()) {
    // Multiline collection mode
    if (multiline) {
      // Closing fence: only backticks, at least as long as the opening one
      if (/^`+$/.test(rawLine) && rawLine.length >= multiline.fence) {
        tags.push({ k: multiline.k, v: multiline.lines.join('\n') });
        multiline = null;
      } else {
        multiline.lines.push(rawLine);
      }
      continue;
    }

    // Skip empty lines and comments
    if (rawLine === '' || rawLine.startsWith('//')) continue;

    // Try to parse as a single-line key-value entry
    const parsed = parseKVLine(rawLine);
    if (parsed) {
      // A value made only of backticks opens a multiline block
      if (/^`+$/.test(parsed.v)) {
        multiline = { k: parsed.k, lines: [], fence: parsed.v.length };
      } else {
        tags.push(parsed);
      }
      continue;
    }

    // Unrecognized line
    invalidLines.push(`  Line ${idx + 1}  ${rawLine}`);
  }

  // An unclosed multiline block is taken as a value as-is
  if (multiline) {
    tags.push({ k: multiline.k, v: multiline.lines.join('\n') });
  }

  return { tags, invalidLines };
}

/**
 * Parse the frequency section text (the part after `---`).
 * Each line has the format `"key" number`.
 *
 * @param freqText  frequency section text
 * @param startLine 1-based line number of the first frequency line in the full text, used for error reporting
 */
function parseFreqSection(
  freqText: string,
  startLine: number
): { freqs: Record<string, number>; invalidLines: string[] } {
  const lines = freqText.split('\n');
  const freqs: Record<string, number> = {};
  const invalidLines: string[] = [];

  for (let idx = 0; idx < lines.length; idx++) {
    const rawLine = lines[idx];
    // Empty lines or comments
    if (rawLine === '' || rawLine.startsWith('//')) continue;

    const parsed = parseKVLine(rawLine);
    if (parsed) {
      const n = parseInt(parsed.v, 10);
      if (!isNaN(n) && n > 0) {
        freqs[parsed.k] = n;
        continue;
      }
    }
    // Malformed line
    invalidLines.push(`  Line ${startLine + idx}  ${rawLine}`);
  }

  return { freqs, invalidLines };
}

/**
 * Parse the full text used by the editor and the importer.
 *
 * The last `\n---` is used as the separator between the tag section and the
 * frequency section, so the tag section may safely contain `---` lines
 */
export function parseFullText(fullText: string): ParsedFullText {
  const sepIdx = fullText.lastIndexOf('\n---');
  let entryText: string;
  let freqText: string;

  if (sepIdx === -1) {
    entryText = fullText;
    freqText = '';
  } else {
    entryText = fullText.slice(0, sepIdx);
    // Skip `\n---` itself (4 characters)
    freqText = fullText.slice(sepIdx + 4);
  }

  // Parse the tag section (tags are ignored here; only invalid lines matter)
  const { invalidLines: tagInvalid } = parseKVText(entryText);

  // Compute the 1-based line number where the frequency section starts
  const entryLineCount = entryText.split('\n').length;
  const freqStartLine = sepIdx === -1 ? entryLineCount + 1 : entryLineCount + 1;

  const { freqs, invalidLines: freqInvalid } = parseFreqSection(freqText, freqStartLine);

  return {
    entryText,
    freqs,
    invalidLines: [...tagInvalid, ...freqInvalid],
  };
}

/** Format entries as a pretty flat array of pairs, with a trailing comma */
export function formatFlatArray(arr: string[], indent: number = 2) {
  const pad = ' '.repeat(indent);
  let result = '[\n';
  for (let i = 0; i < arr.length; i += 2) {
    const group = arr.slice(i, i + 2); // slice clamps at the end automatically
    result += `${pad}${
      group.map(x => JSON.stringify(x)).join(', ')
    },\n`;
  }
  return `${result}]`;
}
