# lazynano

A faster, cleaner, lazier native C fork of GNU nano 9.3 — with zero startup nag banners, on-demand lazy syntax loading, smart editing defaults, and a built-in interactive **Config Mode** to customize shortcuts, presets, toggles, and themes to fit you.

## Features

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
- **Interactive Config Mode (`lazynano --config`, or `F2` / `Alt+2` inside the editor):**
  - **Presets & Theme:** Switch shortcut profiles (**Classic Nano**, **Lazy Modern** `^S/^Q/^F/^Z/^X/^C/^V`, **Termux Compact**), color themes (**Default**, **Ocean**, **Forest**, **Amber**, **Mono**), and tab size (`2`/`4`/`8`).
  - **Live Key Rebinder:** Select any action and press any `Ctrl+key`, `Alt+key`, or `F1–F12` combo to rebind it immediately with automatic conflict safety (never leaves `Exit` unreachable).
  - **Lazy Feature Toggles:** Toggle line numbers, auto-indent, softwrap, auto-close pairs, auto-save on exit, fast writeout, bottom help bar, mouse, minibar, and more.
  - **Save & Apply:** Writes clean human-readable `~/.config/lazynano/lazynanorc` and applies changes live in the current session without restarting.

---

## Full Building & Installation Steps

### 1. Termux (Android ARM64 / ARM / x86_64)

#### Install build dependencies
```bash
pkg update
pkg install -y git clang make ncurses libandroid-support file
```

#### Clone the repository
```bash
git clone https://github.com/PolskieWin/lazynano.git
cd lazynano
```

#### Quick build & global install (recommended)
```bash
./build.sh --install
```
This builds `src/lazynano` with `-O3`, `-Wl,--as-needed`, and `-landroid-support`, strips the binary, and installs it globally to `$PREFIX/bin/lazynano` (`/data/data/com.termux/files/usr/bin/lazynano`) so you can run `lazynano` from **any directory** (not just `~`).

#### Manual step-by-step build (Termux)
If you prefer to run every step manually:
```bash
# 1. Configure for Termux prefix and system /etc/nanorc syntax includes
./configure \
  --prefix="$PREFIX" \
  --sysconfdir="$PREFIX/etc" \
  --disable-nls \
  --enable-utf8 \
  CFLAGS="-O3 -pipe"

# 2. Build gnulib helper archive
make -j"$(nproc)" -C lib

# 3. Build lazynano binary (linking libandroid-support for fast ncurses initscr)
make -j"$(nproc)" -C src \
  CFLAGS="-O3 -pipe -Wall" \
  LDFLAGS="-Wl,--as-needed" \
  LIBS="-landroid-support -lmagic -L$PREFIX/lib -Wl,-rpath=$PREFIX/lib -Wl,--enable-new-dtags -lncursesw"

# 4. Strip debug symbols (optional, shrinks binary)
strip src/lazynano

# 5. Install globally to $PREFIX/bin/lazynano
install -m 755 src/lazynano "$PREFIX/bin/lazynano"
```

---

### 2. Linux (Debian / Ubuntu / Arch / Fedora)

#### Install build dependencies

- **Debian / Ubuntu:**
  ```bash
  sudo apt update
  sudo apt install -y git build-essential libncurses-dev libmagic-dev pkg-config
  ```
- **Arch Linux:**
  ```bash
  sudo pacman -S --needed git base-devel ncurses file pkgconf
  ```
- **Fedora / RHEL:**
  ```bash
  sudo dnf install -y git gcc make ncurses-devel file-devel pkgconf-pkg-config
  ```

#### Clone, build & install globally (`/usr/local/bin/lazynano`)
```bash
git clone https://github.com/PolskieWin/lazynano.git
cd lazynano

./configure \
  --prefix=/usr/local \
  --sysconfdir=/etc \
  --disable-nls \
  --enable-utf8 \
  CFLAGS="-O3 -pipe"

make -j"$(nproc)" -C lib
make -j"$(nproc)" -C src CFLAGS="-O3 -pipe -Wall" LDFLAGS="-Wl,--as-needed"
strip src/lazynano
sudo install -m 755 src/lazynano /usr/local/bin/lazynano
```

*(To install without root for your user only, pass `PREFIX_DIR="$HOME/.local" ./build.sh --install` and ensure `~/.local/bin` is in your `PATH`.)*

---

### 3. Verify Installation

Run from any directory outside `~`:
```bash
cd /
command -v lazynano
lazynano --version
```

### 4. Uninstall

- **Termux:**
  ```bash
  rm -f "$PREFIX/bin/lazynano"
  ```
- **Linux:**
  ```bash
  sudo rm -f /usr/local/bin/lazynano
  ```

---

## Quick Usage

```bash
lazynano file.txt          # Edit file from any directory with classic keys + lazy defaults
lazynano --config          # Open standalone interactive Config Mode
lazynano --version         # Print version info
lazynano --help            # Show CLI options
```

Inside the editor:
- `F2` or `Alt+2` — Open **Config Mode** live
- `Alt+1` — Duplicate current line (or marked lines)
- `Alt+3` — Toggle comment
- `Alt+4` — One-key Save & Quit
- `^S` — Quick Save (no prompt)
- `^O` / `^X` — Classic Write Out / Exit (customizable via Config Mode)

Config file location:
- `$XDG_CONFIG_HOME/lazynano/lazynanorc` (default: `~/.config/lazynano/lazynanorc`)

---

## Testing & Benchmarks

```bash
# Run full automated PTY test suite (uses installed lazynano or src/lazynano)
python3 tests/test_lazynano.py

# Test the globally installed binary specifically
LAZYNANO_BIN="$(command -v lazynano)" python3 tests/test_lazynano.py

# Benchmark cold startup latency vs stock nano
LAZYNANO_BIN="$(command -v lazynano)" python3 tests/bench_startup.py
```

Measured on Termux Android ARM64 (25 interleaved cold runs, pinned core, median wall time):

| Scenario | Stock GNU nano 9.3 | `lazynano` | Speedup |
|---|---:|---:|---:|
| Empty buffer | 40.56 ms | **30.18 ms** | **1.34x** |
| Plain text (`.txt`) | 39.17 ms | **31.73 ms** | **1.23x** |
| C source (`.c`) | 47.97 ms | **41.78 ms** | **1.15x** |
| Python (`.py`) | 43.55 ms | **37.92 ms** | **1.15x** |

## License

GNU General Public License v3.0 or later (forked from GNU nano 9.3). See [COPYING](COPYING).
