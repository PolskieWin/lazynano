# lazynano

A faster, cleaner, lazier native C fork of GNU nano 9.3 — with zero startup nag banners, on-demand lazy syntax loading, **Split View (`^D`)**, free-cursor editing, 12 full-canvas coding themes, a built-in **Plugins & Themes Manager (`^S`)**, and an interactive **Config Mode (`^Z`)**.

## Features

- **Zero startup clutter:** Completely removes the hardcoded `"Welcome to nano.  For basic help, type Ctrl+G."` welcome banner and `"^W = Ctrl+W"` hint nags. Opens straight into your file.
- **Faster startup (true lazy loading):**
  - Defers `include` syntax globs instead of parsing 40+ `.nanorc` files on every boot.
  - Empty buffers load **0** syntax files; known file types (`.c`, `.py`, `.sh`, `.js`, `.json`, `.md`, `.rs`, `.go`, etc.) probe and parse only their single matching syntax file on demand.
  - Defers quoting regex compilation (`quotereg`) until justify is actually invoked.
  - Snappier `Esc` / `Alt` response (`escdelay = 10ms` vs `50ms`).
- **Split View (`^D`, customizable in Config Mode):**
  - Press `^D` to open a live split pane (auto-horizontal top/bottom on narrow/mobile screens `< 90` cols; auto-vertical left/right on wide screens `>= 90` cols).
  - Press `^D` again while split for the 1-key menu: `[Space/s]` Switch pane, `[o]` Open file in active pane, `[n]` New empty buffer in active pane, `[v]` Flip Horizontal/Vertical, `[c]` Close split, `[Esc]` Cancel.
  - Mouse click on the inactive pane focuses it immediately; closing buffers or resizing terminals handles split state safely.
  - Rebind `Split View` (`lazysplit`) to any shortcut in `^Z` Config Mode (`2:Shortcuts`).
- **Move freely before typing (`freecursor`):**
  - Move `Up`, `Down`, `Left`, and `Right` freely across an empty buffer or past line ends even when you haven't typed a single character yet.
  - Moving without typing never marks the buffer modified, so `^X` exits cleanly without save prompts.
- **Classic Nano shortcuts by default — customizable on boot:**
  - Keeps Classic Nano shortcuts (`^O`, `^X`, `^W`, `^K`, `^U`, `M-U`, `M-E`, `^G`) out of the box, with `^Z` for Config Mode and `^S` for Plugins & Themes.
  - Loads `~/.config/lazynano/lazynanorc` automatically on every launch so custom presets, themes, and keybindings apply on boot.
- **Lazier editing out of the box:**
  - Enabled automatically: line numbers, free cursor movement, auto-indent, softwrap, smart home, mouse support, quick-blank statusbar, 4-space tab width, and smart auto-closing pairs (`()`, `[]`, `{}`, `""`, `''`) with skip-over and paired backspace deletion.
  - One-key **Duplicate Line** (`Alt+1` / `M-1`) with full undo support.
  - One-key **Save & Quit** (`Alt+4` / `M-4`) without prompts on named files.
  - One-key **Quick Save** (`Alt+5` / `M-5`) and optional **Fast WriteOut** (`set fastwrite`).
- **Interactive Config Mode (`^Z`, `F2`, or `lazynano --config`):**
  - Switch shortcut profiles (**Classic Nano**, **Lazy Modern**, **Termux Compact**), coding themes, and tab size (`2`/`4`/`8`).
  - **Live Key Rebinder:** Select any action and press `Ctrl+key`, `Alt+key`, or `F1–F12` to rebind immediately with automatic conflict protection.
  - Toggle all lazy & editor features live and save to `~/.config/lazynano/lazynanorc`.
- **Plugins & Themes Manager (`^S` or `lazynano --plugins`):**
  - **12 Full-Canvas Developer Coding Themes** (colors the entire editor canvas, gutter, title bar, status bar, selection, AND blends syntax highlighting seamlessly into the canvas background):
    - `default`, `darkblue` (**Dark Blue / Midnight**), `tokyonight` (**Tokyo Night**), `dracula` (**Dracula**), `catppuccin` (**Catppuccin Mocha**), `nord` (**Nord**), `gruvbox` (**Gruvbox Dark**), `onedark` (**One Dark**), `monokai` (**Monokai Pro**), `solarized` (**Solarized Dark**), `githubdark` (**GitHub Dark**), `everforest` (**Everforest**).
  - **Custom Themes:** Create themes right inside `^S` -> `2:Themes` (`a`) or drop `.theme` files into `~/.config/lazynano/themes/`.
  - **Real Plugin Engine:** Ships with 6 built-in plugins ready to run or toggle ON/OFF (`Trim Whitespace`, `Auto Chmod +x`, `Format JSON`, `Sort Lines`, `Insert Timestamp`, `Git Quick Status`), plus create custom plugins right inside `^S` (`a`) or drop `.plugin` files into `~/.config/lazynano/plugins/` with optional custom shortcuts!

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

# 4. Strip debug symbols (optional)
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

*(For user-only install without root: `PREFIX_DIR="$HOME/.local" ./build.sh --install`.)*

---

### 3. Verify & Uninstall

Verify from any directory outside `~`:
```bash
cd /
command -v lazynano
lazynano --version
```

Uninstall:
```bash
rm -f "$PREFIX/bin/lazynano"         # Termux
sudo rm -f /usr/local/bin/lazynano   # Linux
```

---

## Quick Usage & Shortcuts

```bash
lazynano file.txt          # Edit file from any directory
lazynano --config          # Standalone Config Mode
lazynano --plugins         # Standalone Plugins & Themes Manager
```

Default Classic shortcuts inside editor:
- `^Z` (or `F2` / `Alt+2`) — **Config Mode** (profiles, key rebinder, toggles, themes)
- `^S` — **Plugins & Themes Manager** (enable/run/create plugins & coding themes)
- `^D` — **Split View** (first press splits; press again for `[Space]` Switch / `[o]` Open / `[n]` New / `[v]` H/V / `[c]` Close)
- `^O` / `^X` — Classic Write Out / Exit
- `Alt+1` — Duplicate current line (or marked lines)
- `Alt+3` — Toggle comment
- `Alt+4` — One-key Save & Quit
- `Alt+5` — Quick Save (no prompt)
- Arrow keys — Move freely even before typing (`freecursor`)

### Writing Custom Plugins & Themes

Drop `.plugin` files into `~/.config/lazynano/plugins/` (or create via `^S` -> `a`):
```ini
name=Uppercase Buffer
description=Convert buffer text to uppercase
type=filter
enabled=1
key=M-9
exec=tr a-z A-Z
```
Supported plugin `type` values: `filter`, `insert`, `command`, `hook_save`, `rc`.

Drop `.theme` files into `~/.config/lazynano/themes/` (or create via `^S` -> `2` -> `a`):
```ini
editorcolor=#EEF,#013
titlecolor=bold,#FFF,#026
numbercolor=#6AF,#013
statuscolor=bold,#012,#5CF
keycolor=bold,#5DF,#013
functioncolor=#CDF,#013
selectedcolor=#012,#6CF
errorcolor=bold,#FFF,#B22
```

---

## Testing & Benchmarks

```bash
LAZYNANO_BIN="$(command -v lazynano)" python3 tests/test_lazynano.py
LAZYNANO_BIN="$(command -v lazynano)" python3 tests/bench_startup.py
```

## License

GNU General Public License v3.0 or later (forked from GNU nano 9.3). See [COPYING](COPYING).
