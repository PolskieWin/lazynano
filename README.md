# lazynano (`lzn`)

A faster, cleaner, lazier native C fork of GNU nano 9.3 — with zero startup nag banners, on-demand lazy syntax loading, smart editing defaults, and a built-in interactive **Config Mode** to tailor shortcuts, presets, toggles, and themes to fit you.

## What Makes `lazynano` Better

- **Zero startup clutter:** Completely removes the hardcoded `"Welcome to nano.  For basic help, type Ctrl+G."` welcome banner and `"^W = Ctrl+W"` hint nags. Opens straight into your file.
- **Faster startup (true lazy loading):**
  - Defers `include` syntax globs instead of parsing 40+ `.nanorc` files on every boot.
  - Empty buffers load **0** syntax files; known file types (`.c`, `.py`, `.sh`, `.js`, `.json`, `.md`, `.rs`, `.go`, etc.) probe and parse only their single matching syntax file on demand.
  - Defers quoting regex compilation (`quotereg`) until justify is actually invoked.
  - Snappier `Esc` / `Alt` response (`escdelay = 10ms` vs `50ms`).
- **Classic Nano shortcuts by default — customizable on boot:**
  - Keeps Classic Nano shortcuts (`^O`, `^X`, `^W`, `^K`, `^U`, `^S`, `M-U`, `M-E`, `^G`) out of the box.
  - Loads `~/.config/lazynano/lazynanorc` automatically on every launch so custom presets and keybindings apply on boot.
- **Lazier editing out of the box:**
  - Sensible defaults enabled automatically: line numbers, auto-indent, softwrap, smart home, mouse support, quick-blank statusbar, 4-space tab width, and smart auto-closing pairs (`()`, `[]`, `{}`, `""`, `''`) with skip-over and paired backspace deletion.
  - One-key **Duplicate Line** (`Alt+1` / `M-1`) with full undo support.
  - One-key **Save & Quit** (`Alt+4` / `M-4`) without prompts on named files.
  - Optional **Fast WriteOut** (`set fastwrite`) to make `^O` save named files without filename prompts.
- **Interactive Config Mode (`lazynano --config`, `lzn --config`, or `F2` / `Alt+2` inside editor):**
  - **Presets & Theme:** Switch shortcut profiles (**Classic Nano**, **Lazy Modern** `^S/^Q/^F/^Z/^X/^C/^V`, **Termux Compact**), color themes (**Default**, **Ocean**, **Forest**, **Amber**, **Mono**), and tab size (`2`/`4`/`8`).
  - **Live Key Rebinder:** Select any action and press any `Ctrl+key`, `Alt+key`, or `F1–F12` combo to rebind it immediately with automatic conflict safety (never leaves `Exit` unreachable).
  - **Lazy Feature Toggles:** Toggle line numbers, auto-indent, softwrap, auto-close pairs, auto-save on exit, fast writeout, bottom help bar, mouse, minibar, and more.
  - **Save & Apply:** Writes clean human-readable `~/.config/lazynano/lazynanorc` and applies changes live in the current session without restarting.

> **Why `lzn` instead of `ln`?**  
> `ln` is a core Unix/Termux utility (`/usr/bin/ln`, used to create symlinks). Shadowing `ln` breaks `pkg`, `make`, `npm`, and shell scripts. `lazynano` installs both `lazynano` and the conflict-free short alias `lzn`.

## Build & Install (Termux / Linux)

```bash
./build.sh --install
```

This configures (if needed), builds with `-O3` + `-Wl,--as-needed` (and `-landroid-support` on Termux for fast `initscr`), strips the binary, and installs:
- `~/.local/bin/lazynano`
- `~/.local/bin/lzn` (symlink to `lazynano`)

## Quick Usage

```bash
lzn file.txt          # Open file with classic shortcuts & lazy defaults
lzn --config          # Open standalone interactive Config Mode
lzn --version         # Print version info
```

Inside the editor:
- `F2` or `Alt+2` — Open **Config Mode** live
- `Alt+1` — Duplicate current line (or marked lines)
- `Alt+3` — Toggle comment
- `Alt+4` — One-key Save & Quit
- `^S` — Quick Save (no prompt)
- `^O` / `^X` — Classic Write Out / Exit (customizable via Config Mode)

## Testing & Benchmarks

```bash
python3 tests/test_lazynano.py
python3 tests/bench_startup.py
```

Measured on Termux Android ARM64 (25 interleaved cold runs, pinned core, median wall time):

| Scenario | Stock GNU nano 9.3 | `lazynano` (`lzn`) | Speedup |
|---|---:|---:|---:|
| Empty buffer | 40.56 ms | **30.18 ms** | **1.34x** |
| Plain text (`.txt`) | 39.17 ms | **31.73 ms** | **1.23x** |
| C source (`.c`) | 47.97 ms | **41.78 ms** | **1.15x** |
| Python (`.py`) | 43.55 ms | **37.92 ms** | **1.15x** |

## License

GNU General Public License v3.0 or later (forked from GNU nano 9.3). See `COPYING`.
