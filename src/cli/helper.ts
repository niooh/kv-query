// `summary` describes the action, `desc` describes the detailed specifics without duplicating `summary`.
export const HELP: Record<string, any> = {
  get: {
    summary: 'get entries by searching tags',
    usage: 'get <option> [terms]',
    desc: `options:
  -a     list all entries, sorted by access frequency
  -s     strict match, OR logic
  -sa    strict match, AND logic
  -c     contains match, OR logic
  -ca    contains match, AND logic

notes:
  strict mode matches whole tags (split by " | ")
  contains mode matches any substring in tags

  \`[terms]\` refer to one or more keywords separated by spaces

alias:
  you can omit the \`get -\` prefix and just type \`c, s, ca, sa\` directly.

examples:
  get -a
  get -s fruit
  get -sa fruit red
  get -ca vegetable red`,
  },

  ls: {
    summary: 'list all entries (alias for `get -a`)',
    usage: 'ls',
    desc: '',
  },

  add: {
    summary: 'add a new entry to the end',
    usage: 'add <key> <value>',
    desc: `examples:
  add "simple" "value"
  add "tag1 | tag2" new content`,
  },

  clear: {
    summary: 'clear all panel output',
    usage: 'clear',
    desc: '',
  },

  edit: {
    summary: 'edit entries in a textarea',
    usage: 'edit',
    desc: `notes:
  open a textarea with the current data for editing.
  the data consists of two sections separated by a line containing only \`---\`.

edit content structure:
  above \`---\`: tag-value entries.
  below \`---\`: frequency records (only shown for entries with frequency > 0).

format rules:
  each entry line follows \`"<key>" <value>\`
  • The key is enclosed in double quotes and may contain escaped characters: \`\\"\` for a literal double quote and \`\\\\\` for a backslash.
  • The value is everything after the closing quote and a single space, it does not need quotes and can contain any characters.
  • Multiline values are supported using Markdown-like fenced blocks, such as \` "<key>" \`\\n...\\n\` \`. Start the value with a run of backticks and end it with a line of the same number of backticks.

  each frequency line follows \`"<key>" <positive integer>\`
  • The integer represents how many times the entry has been accessed (click frequency).
  • lines starting with \`//\` are treated as comments and ignored.
  • empty lines are ignored.
  • a line that doesn't match either format will be reported as invalid and skipped when saved.

  the frequency section is optional. If omitted, no frequency changes are applied.
  when you save, the app parses the text, updates entries and frequencies, and rebuilds the search index instantly.

  use \`import\` and \`export\` to manage your data.

format example:
  "tag1 | tag2" some content
  "tag3" \`
  multi-line
  content
  \`
  "tag4" \`\`
  \`
  \`\`
  ---
  "tag3" 1
  "tag4" 2`,
  },
  
  import: {
    summary: 'import data from file or editor',
    usage: 'import [-a, -e]',
    desc: `default: replace all entries by importing from a local file

options:
  -a     append to existing entries
  -e     use text editor to paste/type data instead of file
  -f     import from file

examples:
  import        // replace, from file
  import -a     // append, from file
  import -e     // replace, via editor
  import -e -a  // append, via editor`,
},
  
  export: {
    summary: 'export data as text',
    usage: 'export [-f | -c | -e]',
    desc: `default: -f

options:
  -f     export full data as kv_data_YYYY-MM-DD.txt
  -e     export entries as flat JS array, omitting frequencies
  -c     copy to clipboard

examples:
  export
  export -c
  export -e
  export -e -c`,
  },
  
  c: {
    summary: 'alias for `get -c`',
    usage: 'c [terms]',
    desc: 'notes: contains match, OR logic',
  },
  s: {
    summary: 'alias for `get -s`',
    usage: 's [terms]',
    desc: 'notes: strict match, OR logic',
  },
  ca: {
    summary: 'alias for `get -ca`',
    usage: 'ca [terms]',
    desc: 'notes: contains match, AND logic',
  },
  sa: {
    summary: 'alias for `get -sa`',
    usage: 'sa [terms]',
    desc: 'notes: strict match, AND logic',
  },

};

export function usageOf(name: string): string {
  return `usage: ${HELP[name]?.usage || name}`;
}

/* Generate detailed help text for a single command. */
export function commandHelpText(name: string) {
  if (name === 'help') {
    return allHelpText();
  }

  const item = HELP[name];
  if (!item) return `unknown command: ${name}`;
  return `  ${name} -> ${item.summary}

usage:
  ${item.usage}
\n${item.desc}`;
}

export function allHelpText(): string {
  const rows = Object.entries(HELP)
    .map(([name, item]) => `  ${name.padEnd(8)} ${item.summary}`)
    .join('\n');

  return `commands:
${rows}

usage:
  help <command>
  <command> -h

examples:
  import -h
  export -f
  help edit`;
}
