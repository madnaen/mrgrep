# mrgrep (`mg`)

Ultra-fast native text **and** binary/hex code search tool built with a zero-copy `mmap` + `pthread` multi-threaded C99 engine, alongside the pure [Mora](https://github.com/MuaraAI/Mora) (`src/main.mr`) implementation.

## Features

- **Zero-copy `mmap` I/O** with fast byte scanning (`memmem` / `memchr`)
- **Multi-threaded scanning** (`pthread`, up to 8 workers on directories with >16 files)
- **Binary / hex search mode** (`-x` / `--hex`) compatible with `bgrep`-style workflows
- **Smart `.gitignore` support** + automatic skipping of `.git`, `node_modules`, `target`, and binary extensions
- **ANSI colored output** when writing to a TTY (`--no-color` to disable)
- **Tiny native binary**: ~51 KB compiled with `cc -O3 -pthread`

## Benchmark

Average of **20 warm runs** on `src/main.mr` (pattern: `"walk_dir"` / hex: `77616c6b5f646972`). Lower is faster.

![mrgrep benchmark comparison](docs/benchmark.svg)

| Rank | Tool | Avg / run | Mode |
| :---: | :--- | :---: | :--- |
| 1 | **`mrgrep -x` (`mg -x`)** | **2.50 ms** | Binary / hex |
| 2 | **`mrgrep` (`mg`)** | **2.56 ms** | Text |
| 3 | **`mora-grep`** | **2.78 ms** | Text (pure Mora) |
| 4 | **`grep`** | **3.08 ms** | Text |
| 5 | **`bgrep`** | **3.25 ms** | Binary / hex |
| 6 | **`ripgrep` (`rg`)** | **4.73 ms** | Text |

Re-run the benchmark anytime:

```bash
make bench
```

> **Note:** On single/small files, `mrgrep`'s minimal startup gives it an edge over `ripgrep` and `bgrep`. On massive multi-GB repositories with complex regexes, `ripgrep`'s regex automaton and SIMD pipeline remain the benchmark standard.

## Build & Install

```bash
make            # builds ./mrgrep and ./mg symlink
make test       # runs smoke tests (tests/smoke.sh)
make install    # installs mrgrep and mg to ~/.local/bin
```

Optional pure Mora build:

```bash
make mora       # compiles src/main.mr -> ./mora-grep
```

## Usage

```bash
mrgrep [OPTIONS] <pattern> [path]
mg     [OPTIONS] <pattern> [path]
```

| Option | Description |
| :--- | :--- |
| `-x, --hex` | Binary/hex pattern search (prints byte offset `0x...`) |
| `-i, --ignore-case` | Case-insensitive search |
| `-l, --files-with-matches` | Print only matching file paths |
| `-c, --count` | Print match count per file |
| `-v, --invert-match` | Select non-matching lines |
| `-e, --ext <EXT>` | Filter by file extension (e.g. `mr`, `c`, `rs`) |
| `--hidden` | Include hidden dotfiles and directories |
| `--no-color` | Disable ANSI colored output |
| `--no-line-number` | Hide line numbers |
| `-h, --help` | Show help message |

### Examples

```bash
mg "walk_dir" src
mg -i -e mr "config" .
mg -l "mmap" src
mg -c "walk_dir" src/main.mr
mg -x 77616c6b5f646972 src/main.mr
```

## Repository Structure

```text
mrgrep/
├── src/
│   ├── mrgrep.c          # mmap + pthread C99 engine
│   └── main.mr           # Pure Mora implementation (mora-grep)
├── tests/
│   └── smoke.sh          # Automated CLI smoke tests
├── scripts/
│   └── bench.py          # Reproducible benchmark script
├── docs/
│   └── benchmark.svg     # Benchmark visualization
├── Makefile
├── mora.toml
├── .gitignore
├── LICENSE
└── README.md
```

## License

MIT — see [LICENSE](LICENSE).
