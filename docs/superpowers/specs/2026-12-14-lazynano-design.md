# lazynano Design Specification

## Intent & Why
`lazynano` (`lzn`) is a native C fork of GNU nano 9.3 built for instant, noise-free, zero-friction terminal editing. It removes startup clutter (including the hardcoded `"Welcome to nano.  For basic help, type Ctrl+G."` banner), cuts startup latency with true on-demand lazy syntax loading and deferred regex compilation, ships lazier editing ergonomics while preserving Classic Nano shortcuts by default, and adds an interactive **Config Mode** (`lazynano --config` or `F2`/`M-2`) that edits shortcut profiles, individual keybindings, toggles, and themes both live in-session and persistently on boot.

## Goals
- Real native C binary (`lazynano`) with short symlink `lzn` (never shadows coreutils `ln`).
- Zero startup welcome banner or keybinding hint nags.
- Measurably faster startup than stock `nano` via lazy syntax loading and deferred regex compilation.
- Classic Nano shortcuts by default (`^O`, `^X`, `^W`, `^K`, `^U`, `^S`, `M-U`, `M-E`, etc.).
- Lazy out-of-the-box ergonomics: line numbers, auto-indent, softwrap, smart home, mouse support, quick blank, 4-space tab width, auto-closing brackets/quotes, one-key duplicate line, one-key save-and-quit, optional fast write-out without filename prompts.
- Built-in interactive Config Mode (`--config`, `F2`, `M-2`) supporting:
  - Shortcut presets (`classic`, `modern`, `termux`) loaded automatically on boot.
  - Live single-key rebinding with conflict clearing and `Esc` cancel.
  - Feature toggles (`linenumbers`, `autoindent`, `softwrap`, `autoclose`, `saveonexit`, `fastwrite`, `nohelp`, `smarthome`, `mouse`, `tabstospaces`, `constantshow`, `minibar`, `trimblanks`, `casesensitive`) and color themes (`default`, `ocean`, `forest`, `amber`, `mono`).
  - Clean human-readable persistence to `~/.config/lazynano/lazynanorc` (or `$XDG_CONFIG_HOME/lazynano/lazynanorc`) applied immediately in the running editor and loaded on every launch.

## Non-Goals / Anti-Goals
- Do not shadow or replace `/data/data/com.termux/files/usr/bin/ln`.
- Do not add external runtime dependencies beyond `ncursesw` + standard libc.
- Do not break GNU nano compatibility for standard flags (`-f`, `-I`, `-l`, `-Y`, `-z`, etc.) or valid `.nanorc` syntax files.
- Do not silently corrupt user buffers or allow vital actions (`exit`, `cancel`) to become completely unbound.

## Constraints
- Platform: Termux on Android ARM64 (`aarch64`), built with `clang` + `make` + `libncursesw` (no `autoconf`/`automake` required).
- Never use `/tmp` in code/tests; respect `$TMPDIR`.
- Install target: `~/.local/bin/lazynano` and `~/.local/bin/lzn`.
- Distribution: private GitHub repository `Polskiewin/lazynano`.

## Approaches Considered
1. **Direct C fork of GNU nano 9.3 (Chosen):** Compiles natively on Termux, allows deleting hardcoded startup messages, implementing real lazy syntax file loading in C, adding low-level auto-close/duplicate/quicksave editing primitives with full undo support, and building a native ncurses Config Mode that live-rebuilds `sclist` and color pairs.
2. **Shell wrapper + `.nanorc` pack (Rejected):** Cannot remove hardcoded `"Welcome to nano"` cleanly, cannot defer syntax file I/O in C, cannot add auto-close pairs or native in-editor key rebinding.
3. **Rewrite editor from scratch (Rejected):** Unnecessarily loses nano's mature UTF-8, undo/redo, softwrap, and syntax highlighting engine.
