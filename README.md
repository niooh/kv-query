<p align="center">
  <img src="docs/figures/logo.png" alt="kv-query logo" width="160px"/>
  <br>
  English | <a href="./docs/zh-CN/README.md">简体中文</a>
</p>

A lightweight key-value query tool for storing and searching entries using a simple text format.<br>
The most common search pattern is known to be direct **key -> value** lookup. In practice, though, you often need multiple keys to point to one value, one key to match several values, or even a partial match on the key.<br>
This project handles exactly those scenarios: ***get the results you want with minimal typing while keeping your mental model simple***.

## Features

- Easy-to-write key-value entries, e.g., `"tag1 | tag2" value`
- Strict or partial keyword search with AND/OR logic
- High performance: rapid querying and rendering of tens of thousands of entries.
- **Web UI**: single HTML with a command-line-like interface.
- **Terminal CLI**: single native binary.
> **Note:** The Web UI and Terminal CLI are independent, optional interfaces. You do not need to set up both.

## Data source

The initial data for both interfaces is a flat array where keys and values alternate:

- **Web UI** <- `src/web/data/raw.js` (loaded at first launch, then persisted in `localStorage`)

```js
// [k1, v1, k2, v2, ...]
export const KV_DATA = [
  "apple | fruit | red", "A sweet red fruit",
  "banana | fruit | yellow", "A long yellow fruit",
  …
];
```

- **Terminal CLI** <- `dist/config.js` (evaluated at runtime by embedded QuickJS)

```js
const color = "red";

var separator = " | ";

var KV_DATA = [
  `apple | fruit | ${color}`, "A sweet red fruit",
  "banana | fruit | yellow", "A long yellow fruit",
  …
];
```

`separator` must be declared with `var`; if omitted, it defaults to `" | "`.

If you don't want to modify the initial data yourself, you can directly download pre-built versions from the [Releases Page](https://github.com/niooh/kv-query/releases/) to try out the tool. Note that these builds may not be up to date.

---

## Web UI (Browser)

### Start the dev server

You need Node.js ≥ 22.18.0 installed.

```bash
# git clone https://github.com/niooh/kv-query.git && cd kv-query/

pnpm install
pnpm run dev  # open http://localhost:5173
```

### Build

```bash
pnpm run build  # output to dist/index.html
```

The build inlines all assets into a single `index.html` that can run offline.

### Usage

#### Commands

Type commands into the input box, then results appear below.

| Command | Description |
|---------|-------------|
| `help` | Show all commands |
| `help <cmd>` / `<cmd> -h` | Show help for a specific command |
| `get -a` / `ls` | List all entries, sorted by frequency |
| `get -s [terms]` | Strict match, OR logic |
| `get -sa [terms]` | Strict match, AND logic |
| `get -c [terms]` | Contains match, OR logic |
| `get -ca [terms]` | Contains match, AND logic |
| `add <key> <value>` | Add a new entry to the end |
| `clear` | Clear all panel output |
| `edit` | Open a textarea with the full data for manual editing |
| `import` | Replace (`-a` to append) data from a file or an editor |
| `export` | Download as text or copy to clipboard |

Click on a result value to copy it to the clipboard and increase its frequency automatically, and most‑used entries will rise to the top.<br>
Use `help <cmd>` (e.g. `help edit`) to see full details and examples for each command.

#### Text format for `edit / import / export`

The web UI uses a user-friendly text format for its `edit`, `import`, and `export` commands.

```
"tag1 | tag2 | tag3" the value text
"multi-line key" `
Line 1
Line 2
`
// comments and empty lines are ignored
---
"multi-line key" 5
```

- The section above `---` contains key‑value entries (single or multi‑line).
- The section below `---` is the frequency data (only shown for entries with frequency > 0).
- The key is double‑quoted and supports escaped characters, e.g., `\"`, `\\`.
- Values start right after the closing quote and a single space, and can contain any characters.

### Data persistence

The web UI stores its data (entries + frequencies) in `localStorage`. On first launch it loads the default dataset from `src/web/data/raw.js`.

---

## Terminal CLI (Green portable executable)

### Design
- No data is compiled into the executable. `dist/config.js` is evaluated at runtime by an embedded [QuickJS](https://github.com/quickjs-ng/quickjs) engine (quickjs-ng) and indexed into `dist/index.cache`, both next to `dist/kv_query(.exe)`. Modern JavaScript syntax, including template literals, `const`, arrow functions, destructuring, and spread, is supported.
- Edit `config.js` and relaunch; the cache is validated by a content hash and rebuilt automatically. No recompilation, installer, registry entry, or writes outside the executable's directory.

### Build

Requires a C compiler (MinGW-w64 GCC on Windows, GCC/Clang on POSIX). quickjs-ng is vendored, so no other runtime or toolchain is needed.

```bash
sh scripts/build_cli.sh  # or: scripts\build_cli.bat
```

### Usage

Copy `dist/kv_query(.exe)` and `dist/config.js` together into any folder, then run:

```bash
./kv_query <cmd> [terms]
```

### Commands

| Command           | Description      |
|-------------------|------------------|
| `-h` / `help`     | Show help        |
| `--no-cache`      | Bypass cache reads and writes for this run |
| `--version`       | Show version |
| `ls`              | List all entries |
| `<mode> [terms]`  | Query and print results directly |
| `c <mode> [terms]`| Query and copy selected value to clipboard using OSC 52 |

### Modes

`<mode>` must be one of:

| Mode   | Match type | Logic |
|--------|------------|-------|
| `-s`   | Strict     | OR    |
| `-sa`  | Strict     | AND   |
| `-c`   | Contains   | OR    |
| `-ca`  | Contains   | AND   |


### Example

```
$ ./kv_query -s fruit
  apple | fruit | red  A sweet red fruit
  banana | fruit | yellow  A long yellow fruit
  tomato | fruit | red | vegetable  Botanically a fruit, culinarily a vegetable
  grape | fruit | purple  Small round fruit for wine

$ ./kv_query c -c yellow
  banana | fruit | yellow  A long yellow fruit
Copied.
```

## Contribute

If you want to contribute to this codebase, please read the [Contributing Guide](./.github/CONTRIBUTING.md).
