import { parseCommand } from './parser.ts';
import {
  HELP,
  usageOf,
  commandHelpText,
  allHelpText,
} from './helper.ts';
import {
  getEntries,
  getFreqMap,
  getRawEntries,
  setRawEntries,
  mergeFreq,
} from '../core/data.ts';
import { search } from '../core/query.ts';
import { escapeHTML, escapeKVKey, parseFullText, formatFlatArray } from '../core/kvFormat.ts';
import { copyText, downloadText, pickTextFile } from '../ui/dom.ts';

export interface App {
  state: {
    logs: string[];
  };
  log(msg: string): void;
  logInfo(msg: string): void;
  renderEntries(entries: { k: string; v: string }[]): void;
  clearLogs(): void;
  showEditor(text: string, onSave: (newText: string) => void): void;
}

/** get: list all entries or search by tags */
function cmdGet(app: App, args: string[]) {
  const opt = args[0];
  const terms = args.slice(1);

  let results: { k: string; v: string }[];
  switch (opt) {
    case '-a': results = getEntries(); break;
    case '-s': results = search(terms, true, false); break;
    case '-sa': results = search(terms, true, true); break;
    case '-c': results = search(terms, false, false); break;
    case '-ca': results = search(terms, false, true); break;
    default: throw new Error(`unknown option: ${opt}\n${usageOf('get')}`);
  }

  const freqMap = getFreqMap();
  const sorted = [...results].sort(
    (a, b) => (freqMap[b.k] || 0) - (freqMap[a.k] || 0)
  );

  if (!sorted.length) {
    app.logInfo('no results');
    return;
  }
  app.renderEntries(sorted);
}

/** add: append one entry */
function cmdAdd(app: App, args: string[]) {
  if (args.length < 2) {
    throw new Error(usageOf('add'));
  }
  const key = args[0];
  // The value is every arg after the key, joined by single spaces
  const value = args.slice(1).join(' ');
  const line = `"${escapeKVKey(key)}" ${value}`;
  const current = getRawEntries();
  setRawEntries(current ? current + '\n' + line : line);
  app.logInfo('added 1 entry');
}

/** edit: open the editor for entries and frequencies */
function cmdEdit(app: App) {
  // Initial editor content: tag section, `---`, then freq lines (count > 0 only)
  const raw = getRawEntries();
  const freqMap = getFreqMap();
  // Iterate freqMap so a key never appears twice
  const freqLines = Object.entries(freqMap)
    .filter(([, count]) => count > 0)
    .map(([k, count]) => `"${escapeKVKey(k)}" ${count}`);
  
  const fullText = freqLines.length > 0
    ? raw + '\n---\n' + freqLines.join('\n')
    : raw + '\n---';

  app.showEditor(fullText, (newText: string) => {
    const { entryText, freqs, invalidLines } = parseFullText(newText);

    setRawEntries(entryText);
    mergeFreq(freqs);

    let msg = `saved ${getEntries().length} entries`;
    if (invalidLines.length) {
      msg += `\nskipped:\n${invalidLines.join('\n')}`;
    }
    app.logInfo(msg);
  });
}

/**
 * import: load data from a file (default) or the editor (-e),
 * replacing existing entries unless -a is given.
 */
async function cmdImport(app: App, args: string[]) {
  const mode = args.includes('-a') ? 'append' : 'replace';

  // Get data
  let text: string | null;
  if (args.includes('-e')) {
    text = await new Promise<string | null>(resolve => {
      app.showEditor('', resolve);
    });
    if (!text) return; // editor cancelled
  } else {
    text = await pickTextFile();
    if (!text) return; // file picker cancelled
  }

  const { entryText, freqs, invalidLines } = parseFullText(text);

  // Append or replace the tag section
  if (mode === 'append') {
    const current = getRawEntries();
    setRawEntries(current ? current + '\n' + entryText : entryText);
  } else {
    setRawEntries(entryText);
  }

  mergeFreq(freqs);

  let msg = `imported (mode: ${mode}, ${getEntries().length} entries)`;
  if (invalidLines.length) {
    msg += `\nskipped:\n${invalidLines.join('\n')}`;
  }
  app.logInfo(msg);
}

function cmdExport(app: App, args: string[]) {
  const date = new Date().toISOString().slice(0, 10);

  // -e: export as a flat JS array, no frequencies
  if (args.includes('-e')) {
    const entries = getEntries();
    const flat: string[] = [];
    for (const e of entries) {
      flat.push(e.k, e.v);
    }
    const arrStr = formatFlatArray(flat);

    if (args.includes('-c')) {
      copyText(arrStr);
      app.logInfo('copied flat array to clipboard.');
    } else {
      downloadText(arrStr, `kv_flat_${date}.js`);
      app.logInfo(`exported flat array as kv_flat_${date}.js`);
    }
    return;
  }

  const freqMap = getFreqMap();
  const entries = getEntries();

  const freqLines = Object.entries(freqMap)
    .filter(([, count]) => count > 0)
    .map(([k, count]) => `"${escapeKVKey(k)}" ${count}`);
  
  const fullText = getRawEntries() + '\n---\n' + freqLines.join('\n');
  const filename = `kv_data_${date}.txt`;
  
  if (!args.length || args[0] === '-f') {
    downloadText(fullText, filename);
    app.logInfo(`exported as ${filename}`);
  } else if (args[0] === '-c') {
    copyText(fullText);
    app.logInfo('copied to clipboard.');
  } else {
    throw new Error(`unknown option: ${args[0]}\n${usageOf('export')}`);
  }
}

function cmdHelp(app: App, args: string[]) {
  const name = args[0];
  if (name) {
    app.logInfo(commandHelpText(name));
  } else {
    app.logInfo(allHelpText());
  }
}

export async function runCommand(app: App, line: string) {
  const { name, args } = parseCommand(line);
  if (!name) return;

  // Echo the command; the `>` prefix comes from a ::before pseudo-element
  app.log(`<div class="cmd">${escapeHTML(line)}</div>`);

  try {
    if (name !== 'help' && args.includes('-h')) {
      app.logInfo(commandHelpText(name));
      return;
    }

    switch (name) {
      case 'get':
        cmdGet(app, args);
        break;
      case 'c': case 's':
      case 'ca': case 'sa':
        cmdGet(app, ['-' + name, ...args]);
        break;
      case 'help':
        cmdHelp(app, args);
        break;
      case 'ls':
        cmdGet(app, ['-a']);
        break;
      case 'add':
        cmdAdd(app, args);
        break;
      case 'edit':
        cmdEdit(app);
        break;
      case 'import':
        await cmdImport(app, args);
        break;
      case 'export':
        cmdExport(app, args);
        break;
      case 'clear':
        app.clearLogs();
        break;
      default:
        throw new Error(`unknown command: ${name}\ntype \`help\` to see available commands.`);
    }
  } catch (err) {
    const message = err instanceof Error ? err.message : String(err);
    app.log(`<div class="err">error: ${escapeHTML(message)}</div>`);
  }
}
