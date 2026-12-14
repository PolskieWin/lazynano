#!/usr/bin/env python3
"""Automated end-to-end PTY test suite for lazynano."""

import fcntl
import os
import pty
import re
import select
import shutil
import struct
import subprocess
import sys
import tempfile
import termios
import time

REPO_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BIN = os.environ.get("LAZYNANO_BIN", os.path.join(REPO_DIR, "src", "lazynano"))

ANSI_RE = re.compile(r"\x1b\[[0-9;?]*[a-zA-Z]|\x1b\([A-Za-z0-9]|\x1b[>=<]|\x1b\][^\x07]*\x07")


def strip_ansi(s: str) -> str:
    return ANSI_RE.sub("", s)


class PtySession:
    def __init__(self, args, env=None, rows=24, cols=80, cwd=None):
        self.master, slave = pty.openpty()
        winsize = struct.pack("HHHH", rows, cols, 0, 0)
        fcntl.ioctl(slave, termios.TIOCSWINSZ, winsize)
        full_env = os.environ.copy()
        full_env["TERM"] = "xterm-256color"
        if env:
            full_env.update(env)
        self.proc = subprocess.Popen(
            [BIN] + args,
            stdin=slave,
            stdout=slave,
            stderr=slave,
            env=full_env,
            cwd=cwd,
            close_fds=True,
        )
        os.close(slave)
        self.buf = b""

    def read_some(self, timeout=0.35):
        end = time.monotonic() + timeout
        while True:
            rem = end - time.monotonic()
            if rem <= 0:
                break
            r, _, _ = select.select([self.master], [], [], min(rem, 0.05))
            if r:
                try:
                    chunk = os.read(self.master, 4096)
                    if not chunk:
                        break
                    self.buf += chunk
                except OSError:
                    break
            elif self.proc.poll() is not None:
                break
        return self.buf.decode("utf-8", errors="replace")

    def send(self, data: bytes, wait=0.12):
        os.write(self.master, data)
        if wait > 0:
            self.read_some(wait)

    def wait_exit(self, timeout=4.0):
        end = time.monotonic() + timeout
        while self.proc.poll() is None and time.monotonic() < end:
            self.read_some(0.08)
        if self.proc.poll() is None:
            self.proc.kill()
            self.proc.wait()
            raise AssertionError(
                f"Process did not exit within {timeout}s. Output:\n{strip_ansi(self.buf.decode('utf-8', errors='replace'))[-1000:]}"
            )
        self.read_some(0.05)
        try:
            os.close(self.master)
        except OSError:
            pass
        return self.proc.returncode, self.buf.decode("utf-8", errors="replace")


def make_clean_env(tmpdir):
    home = os.path.join(tmpdir, "home")
    xdg = os.path.join(tmpdir, "xdg")
    os.makedirs(home, exist_ok=True)
    os.makedirs(xdg, exist_ok=True)
    return {"HOME": home, "XDG_CONFIG_HOME": xdg}, home, xdg


def test_cli_branding_and_help():
    v = subprocess.run([BIN, "--version"], capture_output=True, text=True, check=True)
    assert "lazynano 1.0" in v.stdout, f"Unexpected --version: {v.stdout}"
    assert "GNU nano 9.3" in v.stdout, f"Missing upstream credit: {v.stdout}"

    h = subprocess.run([BIN, "--help"], capture_output=True, text=True, check=True)
    assert "Usage: lazynano" in h.stdout
    assert "lzn" not in h.stdout, f"Unexpected lzn reference in --help: {h.stdout}"
    assert "--config" in h.stdout


def test_no_welcome_banner():
    with tempfile.TemporaryDirectory() as td:
        env, _, _ = make_clean_env(td)
        sess = PtySession([], env=env)
        out = strip_ansi(sess.read_some(0.45))
        assert "lazynano 1.0" in out, f"Missing lazynano titlebar: {out!r}"
        assert "Welcome to nano" not in out, f"Welcome banner still present! {out!r}"
        assert "For basic help, type Ctrl+G" not in out, f"Ctrl+G nag still present! {out!r}"
        # Press Backspace at 0,0 — old nano showed "^W = Ctrl+W    M-W = Alt+W"
        sess.send(b"\x08", wait=0.2)
        out2 = strip_ansi(sess.read_some(0.15))
        assert "^W = Ctrl+W" not in out2, f"Old hint banner still present! {out2!r}"
        sess.send(b"\x18", wait=0.05)  # ^X Exit
        rc, _ = sess.wait_exit()
        assert rc == 0, f"Expected exit 0, got {rc}"


def test_classic_shortcuts_default():
    with tempfile.TemporaryDirectory() as td:
        env, _, _ = make_clean_env(td)
        fpath = os.path.join(td, "classic.txt")
        sess = PtySession([fpath], env=env)
        sess.read_some(0.35)
        sess.send(b"hello classic")
        sess.send(b"\x0f", wait=0.15)  # ^O Write Out
        sess.send(b"\r", wait=0.15)    # Confirm filename
        sess.send(b"\x18", wait=0.05)  # ^X Exit
        rc, _ = sess.wait_exit()
        assert rc == 0
        with open(fpath) as f:
            assert f.read() == "hello classic\n"

        # Test ^K cut + ^U paste + M-5 quick save
        sess = PtySession([fpath], env=env)
        sess.read_some(0.3)
        sess.send(b"\x0b")  # ^K cut line
        sess.send(b"\x15")  # ^U paste
        sess.send(b"\x15")  # ^U paste again
        sess.send(b"\x1b5", wait=0.15)  # M-5 quick save (no prompt)
        sess.send(b"\x18", wait=0.05)  # ^X exit
        rc, _ = sess.wait_exit()
        assert rc == 0
        with open(fpath) as f:
            assert f.read() == "hello classic\nhello classic\n"


def test_lazy_autoclose_and_backspace_pair():
    with tempfile.TemporaryDirectory() as td:
        env, _, _ = make_clean_env(td)
        fpath = os.path.join(td, "pairs.py")
        sess = PtySession([fpath], env=env)
        sess.read_some(0.35)
        # Send chars one-by-one like real typing
        for ch in [b"f", b"o", b"o", b"(", b"b", b"a", b"r", b")"]:
            sess.send(ch, wait=0.04)
        sess.send(b"\r", wait=0.06)
        # Open '[' then Backspace -> should delete both '[' and ']'
        sess.send(b"[", wait=0.05)
        sess.send(b"\x7f", wait=0.05)
        # Smart apostrophe inside word should NOT auto-close
        for ch in [b"d", b"o", b"n", b"'", b"t"]:
            sess.send(ch, wait=0.04)
        sess.send(b"\x1b4", wait=0.05)  # M-4 save & quit
        rc, _ = sess.wait_exit()
        assert rc == 0
        with open(fpath) as f:
            content = f.read()
        assert content == "foo(bar)\ndon't\n", f"Unexpected autoclose content: {content!r}"


def test_duplicate_line_and_undo():
    with tempfile.TemporaryDirectory() as td:
        env, _, _ = make_clean_env(td)
        fpath = os.path.join(td, "dup.txt")
        with open(fpath, "w") as f:
            f.write("alpha\n")

        sess = PtySession([fpath], env=env)
        sess.read_some(0.35)
        sess.send(b"\x1b1", wait=0.15)  # M-1 duplicate line
        sess.send(b"\x1b5", wait=0.15)  # M-5 save
        with open(fpath) as f:
            assert f.read() == "alpha\nalpha\n"
        sess.send(b"\x1bu", wait=0.15)  # M-U undo
        sess.send(b"\x1b5", wait=0.15)  # M-5 save
        sess.send(b"\x18", wait=0.05)   # ^X exit
        rc, _ = sess.wait_exit()
        assert rc == 0
        with open(fpath) as f:
            assert f.read() == "alpha\n"


def test_quicksave_exit_and_fastwrite():
    with tempfile.TemporaryDirectory() as td:
        env, _, xdg = make_clean_env(td)
        fpath = os.path.join(td, "quick.txt")
        sess = PtySession([fpath], env=env)
        sess.read_some(0.35)
        sess.send(b"fast!", wait=0.1)
        sess.send(b"\x1b4", wait=0.05)  # M-4 one-key save & quit
        rc, _ = sess.wait_exit()
        assert rc == 0
        with open(fpath) as f:
            assert f.read() == "fast!\n"

        # Enable fastwrite in lazynanorc -> ^O saves named file with NO Enter prompt
        cfgdir = os.path.join(xdg, "lazynano")
        os.makedirs(cfgdir, exist_ok=True)
        with open(os.path.join(cfgdir, "lazynanorc"), "w") as f:
            f.write("set fastwrite\n")

        fw = os.path.join(td, "fw.txt")
        sess = PtySession([fw], env=env)
        sess.read_some(0.35)
        sess.send(b"instant", wait=0.1)
        sess.send(b"\x0f", wait=0.15)  # ^O with NO Enter
        sess.send(b"\x18", wait=0.05)  # ^X exits cleanly if already saved!
        rc, _ = sess.wait_exit()
        assert rc == 0
        with open(fw) as f:
            assert f.read() == "instant\n"


def test_lazy_syntax_loading():
    with tempfile.TemporaryDirectory() as td:
        env, _, _ = make_clean_env(td)
        env["LAZYNANO_DEBUG_STATS"] = "1"

        # 1) Empty buffer -> 0 syntax files loaded!
        sess = PtySession([], env=env)
        sess.read_some(0.3)
        sess.send(b"\x18", wait=0.05)
        rc, out = sess.wait_exit()
        assert rc == 0
        m = re.search(r"syntax_files_loaded=(\d+)", out)
        assert m and int(m.group(1)) == 0, f"Empty buffer loaded syntaxes! {out!r}"

        # 2) C file -> only 1 syntax file loaded (c.nanorc)!
        cfile = os.path.join(td, "hello.c")
        with open(cfile, "w") as f:
            f.write("int main(void) { return 0; }\n")
        sess = PtySession([cfile], env=env)
        sess.read_some(0.3)
        sess.send(b"\x18", wait=0.05)
        rc, out = sess.wait_exit()
        assert rc == 0
        m = re.search(r"syntax_files_loaded=(\d+)", out)
        assert m and int(m.group(1)) <= 1, f"C file loaded too many syntaxes: {m.group(1) if m else out}"

        # 3) Plain text file -> <= 1 syntax file loaded!
        tfile = os.path.join(td, "notes.txt")
        with open(tfile, "w") as f:
            f.write("just plain text\n")
        sess = PtySession([tfile], env=env)
        sess.read_some(0.3)
        sess.send(b"\x18", wait=0.05)
        rc, out = sess.wait_exit()
        assert rc == 0
        m = re.search(r"syntax_files_loaded=(\d+)", out)
        assert m and int(m.group(1)) <= 1, f"TXT file loaded too many syntaxes: {m.group(1) if m else out}"

        # 4) Extensionless python script with shebang -> fallback loads cleanly
        shfile = os.path.join(td, "myscript")
        with open(shfile, "w") as f:
            f.write("#!/usr/bin/env python3\nprint(1)\n")
        sess = PtySession([shfile], env=env)
        sess.read_some(0.3)
        sess.send(b"\x18", wait=0.05)
        rc, _ = sess.wait_exit()
        assert rc == 0

        # 5) --listsyntaxes still lists full set
        ls = subprocess.run([BIN, "--listsyntaxes"], env={**os.environ, **env},
                            capture_output=True, text=True, check=True)
        for name in ("python", "sh", "c", "json"):
            assert name in ls.stdout, f"Missing syntax {name} in --listsyntaxes"


def test_config_mode_standalone_and_boot_persistence():
    with tempfile.TemporaryDirectory() as td:
        env, _, xdg = make_clean_env(td)
        cfgfile = os.path.join(xdg, "lazynano", "lazynanorc")
        assert not os.path.exists(cfgfile)

        # Open standalone Config Mode
        sess = PtySession(["--config"], env=env)
        out = strip_ansi(sess.read_some(0.4))
        assert "lazynano Config Mode" in out, f"Config Mode did not render: {out!r}"

        # Row 0 on Tab 1 is Shortcut Profile -> press Enter to switch Classic -> Modern
        sess.send(b"\r", wait=0.15)
        # Press 's' to Save & Apply (must auto-create ~/.config/lazynano dir!)
        sess.send(b"s", wait=0.2)
        # Quit Config Mode
        sess.send(b"q", wait=0.05)
        rc, _ = sess.wait_exit()
        assert rc == 0
        assert os.path.exists(cfgfile), "Config Mode did not create lazynanorc!"
        with open(cfgfile) as f:
            cfg = f.read()
        assert "set profile modern" in cfg, f"Profile not persisted: {cfg!r}"

        # Fresh boot: verify Lazy Modern shortcuts (M-1 duplicate, ^S save, ^Q quit) work!
        fpath = os.path.join(td, "modern_boot.txt")
        sess = PtySession([fpath], env=env)
        sess.read_some(0.35)
        sess.send(b"modern", wait=0.1)
        sess.send(b"\x1b1", wait=0.15)  # M-1 duplicate line
        sess.send(b"\x13", wait=0.15)  # ^S save
        sess.send(b"\x11", wait=0.05)  # ^Q exit in Modern profile
        rc, _ = sess.wait_exit()
        assert rc == 0
        with open(fpath) as f:
            assert f.read() == "modern\nmodern\n"


def test_config_mode_live_rebind_and_esc_cancel():
    with tempfile.TemporaryDirectory() as td:
        env, _, xdg = make_clean_env(td)
        cfgfile = os.path.join(xdg, "lazynano", "lazynanorc")
        fpath = os.path.join(td, "rebind.txt")

        sess = PtySession([fpath], env=env)
        sess.read_some(0.35)
        # Open Config Mode live via M-2 (Termux-friendly binding)
        sess.send(b"\x1b2", wait=0.3)
        out = strip_ansi(sess.read_some(0.15))
        assert "lazynano Config Mode" in out, f"M-2 did not open Config Mode: {out!r}"

        # Switch to Tab 2 (Shortcuts); row 0 is Exit (^X)
        sess.send(b"2", wait=0.15)
        # Test Esc cancel on key capture
        sess.send(b"\r", wait=0.12)
        sess.send(b"\x1b", wait=0.15)  # Esc alone cancels capture
        out_esc = strip_ansi(sess.read_some(0.1))
        assert "cancelled" in out_esc.lower(), f"Esc did not cancel key capture: {out_esc!r}"

        # Rebind Exit -> ^E
        sess.send(b"\r", wait=0.12)
        sess.send(b"\x05", wait=0.15)  # Ctrl+E

        # Switch to Tab 3 (Toggles): toggle Auto-Save on Exit (index 6: linenumbers=0,
        # freecursor=1, autoindent=2, softwrap=3, autoclose=4, fastwrite=5, saveonexit=6)
        sess.send(b"3", wait=0.12)
        for _ in range(6):
            sess.send(b"j", wait=0.05)
        sess.send(b" ", wait=0.12)  # Toggle saveonexit ON

        # Save & Apply and return to live editor
        sess.send(b"s", wait=0.2)
        sess.send(b"q", wait=0.25)

        # Now in the SAME live session: type text and exit with brand-new ^E!
        sess.send(b"live_rebind", wait=0.1)
        sess.send(b"\x05", wait=0.05)  # ^E -> auto-saves & exits immediately!
        rc, _ = sess.wait_exit()
        assert rc == 0
        with open(fpath) as f:
            assert f.read() == "live_rebind\n"
        with open(cfgfile) as f:
            cfg = f.read()
        assert "bind ^E exit main" in cfg, f"Custom bind missing: {cfg!r}"
        assert "set saveonexit" in cfg, f"Toggle missing: {cfg!r}"

        # Verify persistence on next boot too!
        sess = PtySession([fpath], env=env)
        sess.read_some(0.35)
        sess.send(b"!", wait=0.1)
        sess.send(b"\x05", wait=0.05)  # ^E on next boot!
        rc, _ = sess.wait_exit()
        assert rc == 0
        with open(fpath) as f:
            assert "!" in f.read()


def test_config_mode_conflict_safety_and_tiny_term():
    with tempfile.TemporaryDirectory() as td:
        env, _, xdg = make_clean_env(td)
        cfgfile = os.path.join(xdg, "lazynano", "lazynanorc")

        # Tiny terminal (48x16) + bind Quick Save onto ^X (conflicts with Exit!)
        sess = PtySession(["--config"], env=env, rows=16, cols=48)
        sess.read_some(0.35)
        sess.send(b"2", wait=0.12)  # Shortcuts tab
        sess.send(b"j", wait=0.06)  # Row 1: Config Mode
        sess.send(b"j", wait=0.06)  # Row 2: Plugins & Themes
        sess.send(b"j", wait=0.06)  # Row 3: Split View
        sess.send(b"j", wait=0.06)  # Row 4: Quick Save
        sess.send(b"\r", wait=0.12)
        sess.send(b"\x18", wait=0.15)  # Ctrl+X -> should move Exit to ^Q safely!
        sess.send(b"s", wait=0.2)
        sess.send(b"\x1b", wait=0.15)  # Lone Esc exits Config Mode cleanly
        rc, _ = sess.wait_exit()
        assert rc == 0
        with open(cfgfile) as f:
            cfg = f.read()
        assert "bind ^X savefile main" in cfg, f"Missing savefile rebind: {cfg!r}"
        assert "bind ^Q exit main" in cfg, f"Exit was not safely relocated on conflict: {cfg!r}"

        # Launch lazynano on a file -> verify ^Q exits cleanly (not trapped!)
        fpath = os.path.join(td, "safe.txt")
        sess = PtySession([fpath], env=env)
        sess.read_some(0.35)
        sess.send(b"\x11", wait=0.05)  # ^Q
        rc, _ = sess.wait_exit()
        assert rc == 0


def test_f2_live_config_and_theme_cycling():
    with tempfile.TemporaryDirectory() as td:
        env, _, xdg = make_clean_env(td)
        cfgfile = os.path.join(xdg, "lazynano", "lazynanorc")
        fpath = os.path.join(td, "theme.txt")

        sess = PtySession([fpath], env=env)
        sess.read_some(0.35)
        # Open Config Mode via F2 (xterm SS3 sequence \x1bOQ)
        sess.send(b"\x1bOQ", wait=0.3)
        out = strip_ansi(sess.read_some(0.15))
        assert "lazynano Config Mode" in out, f"F2 did not open Config Mode: {out!r}"

        # Move to Color Theme (row 1 on Tab 1) and cycle 13 times (full wrap -> darkblue)
        sess.send(b"j", wait=0.08)
        for _ in range(13):
            sess.send(b"\r", wait=0.05)
        sess.send(b"s", wait=0.2)
        sess.send(b"q", wait=0.2)
        sess.send(b"\x18", wait=0.05)  # ^X exit
        rc, _ = sess.wait_exit()
        assert rc == 0
        with open(cfgfile) as f:
            cfg = f.read()
        assert "set theme darkblue" in cfg, f"Theme did not persist: {cfg!r}"

        # Relaunch with Ocean theme to verify clean boot with custom theme
        sess = PtySession([fpath], env=env)
        sess.read_some(0.35)
        sess.send(b"\x18", wait=0.05)
        rc, _ = sess.wait_exit()
        assert rc == 0


def test_termux_compact_profile_on_boot():
    with tempfile.TemporaryDirectory() as td:
        env, _, xdg = make_clean_env(td)
        cfgfile = os.path.join(xdg, "lazynano", "lazynanorc")

        # Switch to Termux Compact (Classic -> Modern -> Termux = 2 presses)
        sess = PtySession(["--config"], env=env)
        sess.read_some(0.35)
        sess.send(b"\r", wait=0.1)
        sess.send(b"\r", wait=0.1)
        sess.send(b"s", wait=0.2)
        sess.send(b"q", wait=0.05)
        rc, _ = sess.wait_exit()
        assert rc == 0
        with open(cfgfile) as f:
            assert "set profile termux" in f.read()

        # Boot with Termux Compact: M-1 duplicates, ^/ comments, ^Z Config works, ^Q saves & quits!
        fpath = os.path.join(td, "termux.py")
        with open(fpath, "w") as f:
            f.write("x = 1\n")
        sess = PtySession([fpath], env=env)
        sess.read_some(0.35)
        sess.send(b"\x1b1", wait=0.12)  # M-1 duplicate line -> now on line 2 ("x = 1")
        sess.send(b"\x1f", wait=0.12)  # ^/ toggle comment on line 2 -> "#x = 1"
        sess.send(b"\x11", wait=0.05)  # ^Q one-key Save & Quit
        rc, _ = sess.wait_exit()
        assert rc == 0
        with open(fpath) as f:
            content = f.read()
        assert content == "x = 1\n#x = 1\n", f"Unexpected termux profile output: {content!r}"


def test_unset_autoclose_and_bracketed_paste():
    with tempfile.TemporaryDirectory() as td:
        env, _, xdg = make_clean_env(td)
        cfgdir = os.path.join(xdg, "lazynano")
        os.makedirs(cfgdir, exist_ok=True)

        # 1) With autoclose ON, bracketed paste must NOT double-close delimiters
        fpath1 = os.path.join(td, "paste.txt")
        sess = PtySession([fpath1], env=env)
        sess.read_some(0.35)
        sess.send(b"\x1b[200~fn(x)\x1b[201~", wait=0.15)
        sess.send(b"\x1b4", wait=0.05)  # M-4 save & quit
        rc, _ = sess.wait_exit()
        assert rc == 0
        with open(fpath1) as f:
            assert f.read() == "fn(x)\n"

        # 2) With `unset autoclose`, typing '(' must stay single '('
        with open(os.path.join(cfgdir, "lazynanorc"), "w") as f:
            f.write("unset autoclose\n")
        fpath2 = os.path.join(td, "noauto.txt")
        sess = PtySession([fpath2], env=env)
        sess.read_some(0.35)
        sess.send(b"(", wait=0.08)
        sess.send(b"\x1b4", wait=0.05)
        rc, _ = sess.wait_exit()
        assert rc == 0
        with open(fpath2) as f:
            assert f.read() == "(\n"


def test_open_outside_home_directory():
    with tempfile.TemporaryDirectory() as td:
        env, _, xdg = make_clean_env(td)
        workdir = os.path.join(td, "outside", "nested")
        os.makedirs(workdir, exist_ok=True)

        # Open relative file from nested dir outside $HOME
        sess = PtySession(["outside.txt"], env=env, cwd=workdir)
        sess.read_some(0.35)
        sess.send(b"from outside home", wait=0.1)
        sess.send(b"\x1b4", wait=0.05)  # M-4 save & quit
        rc, _ = sess.wait_exit()
        assert rc == 0
        with open(os.path.join(workdir, "outside.txt")) as f:
            assert f.read() == "from outside home\n"

        # Open --config from '/' (or workdir) and verify config saves to XDG/HOME, not CWD
        sess = PtySession(["--config"], env=env, cwd="/")
        sess.read_some(0.35)
        sess.send(b"s", wait=0.2)
        sess.send(b"q", wait=0.05)
        rc, _ = sess.wait_exit()
        assert rc == 0
        assert os.path.exists(os.path.join(xdg, "lazynano", "lazynanorc"))


def test_ctrl_z_opens_config_mode():
    with tempfile.TemporaryDirectory() as td:
        env, _, _ = make_clean_env(td)
        sess = PtySession([], env=env)
        out0 = strip_ansi(sess.read_some(0.35))
        assert "^Z Config" in out0, f"^Z Config missing from bottom bar: {out0!r}"
        assert "^S Plugins" in out0, f"^S Plugins missing from bottom bar: {out0!r}"
        sess.send(b"\x1a", wait=0.3)  # Ctrl+Z opens Config Mode
        out1 = strip_ansi(sess.read_some(0.15))
        assert "lazynano Config Mode" in out1, f"Ctrl+Z did not open Config Mode: {out1!r}"
        sess.send(b"\x1a", wait=0.2)  # Ctrl+Z closes Config Mode
        sess.send(b"\x18", wait=0.05)  # Ctrl+X exits editor
        rc, _ = sess.wait_exit()
        assert rc == 0


def test_ctrl_s_plugins_filter_and_save_hooks():
    with tempfile.TemporaryDirectory() as td:
        env, _, xdg = make_clean_env(td)

        # 1) Run Format JSON filter via ^S Plugins Manager
        jfile = os.path.join(td, "messy.json")
        with open(jfile, "w") as f:
            f.write('{"b":1,"a":2}\n')
        sess = PtySession([jfile], env=env)
        sess.read_some(0.35)
        sess.send(b"\x13", wait=0.3)  # Ctrl+S opens Plugins & Themes Manager
        out = strip_ansi(sess.read_some(0.15))
        assert "Plugins & Themes Manager" in out, f"Ctrl+S did not open Plugins Manager: {out!r}"
        # Row 0=trim-whitespace, 1=auto-chmod-exec, 2=format-json
        sess.send(b"j", wait=0.06)
        sess.send(b"j", wait=0.06)
        sess.send(b"\r", wait=0.35)  # Run Format JSON now
        sess.send(b"\x1b4", wait=0.05)  # M-4 save & quit
        rc, _ = sess.wait_exit()
        assert rc == 0
        with open(jfile) as f:
            formatted = f.read()
        assert '\n    "b": 1,' in formatted, f"JSON was not formatted: {formatted!r}"

        # 2) Enable Trim Whitespace + Auto Chmod +x hooks via ^S, save a script
        sfile = os.path.join(td, "runme.sh")
        with open(sfile, "w") as f:
            f.write("#!/bin/sh\necho hi   \n")
        sess = PtySession([sfile], env=env)
        sess.read_some(0.35)
        sess.send(b"\x13", wait=0.25)  # Ctrl+S
        sess.send(b" ", wait=0.1)      # Enable Trim Whitespace (row 0)
        sess.send(b"j", wait=0.06)
        sess.send(b" ", wait=0.1)      # Enable Auto Chmod +x (row 1)
        sess.send(b"q", wait=0.2)      # Close Plugins Manager
        sess.send(b"\x1b5", wait=0.2)  # M-5 Quick Save (triggers pre-save trim & post-save chmod)
        sess.send(b"\x18", wait=0.05)  # ^X exit
        rc, _ = sess.wait_exit()
        assert rc == 0
        with open(sfile) as f:
            assert f.read() == "#!/bin/sh\necho hi\n", "Trailing spaces not trimmed on save!"
        assert os.stat(sfile).st_mode & 0o111, "Auto Chmod +x hook did not set executable bit!"
        assert os.path.exists(os.path.join(xdg, "lazynano", "plugins", "trim-whitespace.plugin"))


def test_add_custom_plugin_with_shortcut():
    with tempfile.TemporaryDirectory() as td:
        env, _, xdg = make_clean_env(td)
        fpath = os.path.join(td, "upper.txt")

        sess = PtySession([fpath], env=env)
        sess.read_some(0.35)
        sess.send(b"\x13", wait=0.25)  # ^S Plugins Manager
        sess.send(b"a", wait=0.12)     # Add New Plugin
        sess.send(b"Upper\r", wait=0.1)
        sess.send(b"\r", wait=0.1)     # Keep default type "filter"
        sess.send(b"tr a-z A-Z\r", wait=0.1)
        sess.send(b"M-9\r", wait=0.15) # Bind to Alt+9
        sess.send(b"q", wait=0.2)      # Return to editor

        # Type lowercase text and invoke custom plugin live via M-9!
        sess.send(b"hello plugins", wait=0.1)
        sess.send(b"\x1b9", wait=0.3)  # Alt+9 triggers custom Upper plugin!
        sess.send(b"\x1b4", wait=0.05) # M-4 save & quit
        rc, _ = sess.wait_exit()
        assert rc == 0
        with open(fpath) as f:
            assert f.read() == "HELLO PLUGINS\n"
        assert os.path.exists(os.path.join(xdg, "lazynano", "plugins", "upper.plugin"))

        # Fresh boot: verify custom plugin shortcut M-9 still works on boot!
        fpath2 = os.path.join(td, "upper2.txt")
        sess = PtySession([fpath2], env=env)
        sess.read_some(0.35)
        sess.send(b"boot ok", wait=0.1)
        sess.send(b"\x1b9", wait=0.3)
        sess.send(b"\x1b4", wait=0.05)
        rc, _ = sess.wait_exit()
        assert rc == 0
        with open(fpath2) as f:
            assert f.read() == "BOOT OK\n"


def test_coding_themes_and_custom_theme_creation():
    with tempfile.TemporaryDirectory() as td:
        env, _, xdg = make_clean_env(td)
        cfgfile = os.path.join(xdg, "lazynano", "lazynanorc")

        sess = PtySession(["--plugins"], env=env)
        sess.read_some(0.35)
        sess.send(b"2", wait=0.2)  # Switch to 2:Themes tab
        out = strip_ansi(sess.read_some(0.15))
        for expected in ("Dark Blue", "Tokyo Night", "Dracula", "Catppuccin Mocha", "Nord", "Gruvbox Dark", "One Dark", "Monokai Pro"):
            assert expected in out, f"Missing coding theme '{expected}' in Themes tab: {out!r}"

        # Select Dark Blue (row 1) and apply
        sess.send(b"j", wait=0.08)
        sess.send(b"\r", wait=0.15)
        with open(cfgfile) as f:
            assert "set theme darkblue" in f.read()

        # Create a custom theme via 'a'
        sess.send(b"a", wait=0.12)
        sess.send(b"Deep Navy\r", wait=0.1)
        sess.send(b"\r", wait=0.1)  # default editor #EEF,#013
        sess.send(b"\r", wait=0.1)  # default title bold,#FFF,#026
        sess.send(b"\r", wait=0.1)  # default key bold,#5DF,#013
        sess.send(b"\r", wait=0.15) # default line number #6AF,#013
        sess.send(b"q", wait=0.05)
        rc, _ = sess.wait_exit()
        assert rc == 0

        tfile = os.path.join(xdg, "lazynano", "themes", "deep-navy.theme")
        assert os.path.exists(tfile), "Custom .theme file not created!"
        with open(cfgfile) as f:
            assert "set theme deep-navy" in f.read()

        # Verify lazynano boots cleanly with custom theme on a syntax-highlighted C file!
        cfile = os.path.join(td, "main.c")
        with open(cfile, "w") as f:
            f.write("int main(void) { return 0; }\n")
        sess = PtySession([cfile], env=env)
        sess.read_some(0.35)
        sess.send(b"\x18", wait=0.05)
        rc, _ = sess.wait_exit()
        assert rc == 0


def test_freecursor_move_without_typing():
    with tempfile.TemporaryDirectory() as td:
        env, _, _ = make_clean_env(td)

        # 1) Empty buffer: move Down 4 + Right 6 without typing -> ^X exits with ZERO save prompt!
        sess = PtySession([], env=env)
        sess.read_some(0.35)
        for _ in range(4):
            sess.send(b"\x1b[B", wait=0.04)  # Down arrow
        for _ in range(6):
            sess.send(b"\x1b[C", wait=0.04)  # Right arrow
        sess.send(b"\x18", wait=0.05)  # ^X -> must exit cleanly without prompting!
        rc, _ = sess.wait_exit()
        assert rc == 0

        # 2) Move Down 2 + Right 4 before typing anything -> text lands at row 3, col 5!
        fpath = os.path.join(td, "canvas.txt")
        sess = PtySession([fpath], env=env)
        sess.read_some(0.35)
        for _ in range(2):
            sess.send(b"\x1b[B", wait=0.05)  # Down x2
        for _ in range(4):
            sess.send(b"\x1b[C", wait=0.05)  # Right x4
        sess.send(b"here", wait=0.1)
        sess.send(b"\x1b4", wait=0.05)  # M-4 save & quit
        rc, _ = sess.wait_exit()
        assert rc == 0
        with open(fpath) as f:
            content = f.read()
        assert content == "\n\n    here\n", f"Free cursor placement mismatch: {content!r}"


def test_narrow_44col_termux_compact_no_collision():
    with tempfile.TemporaryDirectory() as td:
        env, _, xdg = make_clean_env(td)
        cfgdir = os.path.join(xdg, "lazynano")
        os.makedirs(cfgdir, exist_ok=True)
        with open(os.path.join(cfgdir, "lazynanorc"), "w") as f:
            f.write("set profile termux\nset theme gruvbox\nset freecursor\n")

        # Match exact Termux phone width (44x30) from user bug report!
        sess = PtySession([], env=env, rows=30, cols=44)
        out = strip_ansi(sess.read_some(0.45))

        # Must NOT show broken "Ins Read Fil" or smashed adjacent key labels
        assert "Ins " not in out, f"Unreachable Ins key shown in Termux Compact: {out!r}"
        assert "Out^" not in out and "Fil^" not in out, f"Bottom bar collision detected: {out!r}"
        assert "^Z Config" in out, f"^Z Config missing on 44-col phone bar: {out!r}"
        assert "^S Plugins" in out, f"^S Plugins missing on 44-col phone bar: {out!r}"
        assert "^D Split" in out, f"^D Split missing on 44-col phone bar: {out!r}"

        # ^Z must open Config Mode in Termux Compact (no F2 required!) and show ALL 4 tabs
        sess.send(b"\x1a", wait=0.3)
        cfg_out = strip_ansi(sess.read_some(0.15))
        assert "lazynano Config Mode" in cfg_out, f"^Z failed in Termux Compact: {cfg_out!r}"
        for tab_lbl in ("1:Mode", "2:Keys", "3:Opts", "4:Save"):
            assert tab_lbl in cfg_out, f"Compact tab '{tab_lbl}' missing at 44 cols: {cfg_out!r}"
        sess.send(b"q", wait=0.2)

        # ^S must open Plugins & Themes Manager and show [ACTIVE] on 44-col Themes tab
        sess.send(b"\x13", wait=0.3)
        sess.send(b"2", wait=0.2)  # Themes tab
        th_out = strip_ansi(sess.read_some(0.15))
        assert "[ACTIVE]" in th_out, f"[ACTIVE] clipped off on 44-col Themes tab: {th_out!r}"
        sess.send(b"q", wait=0.2)

        sess.send(b"\x18", wait=0.05)  # ^X exit
        rc, _ = sess.wait_exit()
        assert rc == 0


def test_split_view_horizontal_vertical_switch_open_close():
    with tempfile.TemporaryDirectory() as td:
        env, _, _ = make_clean_env(td)
        f1 = os.path.join(td, "one.txt")
        f2 = os.path.join(td, "two.txt")
        with open(f1, "w") as f:
            f.write("FIRST_FILE_CONTENT\n")
        with open(f2, "w") as f:
            f.write("SECOND_FILE_CONTENT\n")

        # 1) Narrow screen (48x24) -> ^D opens horizontal split by default
        sess = PtySession([f1], env=env, rows=24, cols=48)
        sess.read_some(0.35)
        sess.send(b"\x04", wait=0.25)  # ^D opens horizontal split (new buffer in bottom pane)
        out = strip_ansi(sess.read_some(0.15))
        assert "Split ON" in out, f"Split did not activate: {out!r}"
        assert "FIRST_FILE_CONTENT" in out, f"Inactive top pane missing original file: {out!r}"
        assert "Bot*" in out, f"Expected Bot* active divider on horizontal split: {out!r}"

        # Type in bottom pane, switch to top pane via ^D + Space, edit top pane, close split
        sess.send(b"BOTTOM_TEXT", wait=0.1)
        sess.send(b"\x04", wait=0.15)  # Split menu
        sess.send(b" ", wait=0.25)     # Switch to top pane (one.txt)
        sw_out = strip_ansi(sess.read_some(0.15))
        assert "Top*" in sw_out, f"Did not switch to Top* pane: {sw_out!r}"
        assert "BOTTOM_TEXT" in sw_out, f"Inactive bottom pane missing typed text: {sw_out!r}"

        # Edit top pane and save via M-5
        sess.send(b"TOP_", wait=0.1)
        sess.send(b"\x1b5", wait=0.15)  # M-5 Quick Save one.txt
        with open(f1) as f:
            assert f.read().startswith("TOP_FIRST_FILE_CONTENT"), "Top pane edit not saved!"

        # Close split via fast burst ^D + c in a single write, then exit both buffers cleanly
        sess.send(b"\x04c", wait=0.25)
        cl_out = strip_ansi(sess.read_some(0.15))
        assert "Split view closed" in cl_out, f"Split close message missing: {cl_out!r}"
        sess.send(b"\x18", wait=0.15)  # Close one.txt (unmodified) -> switches to unsaved bottom buf
        sess.send(b"\x18", wait=0.12)  # Close bottom buf -> asks save?
        sess.send(b"n", wait=0.05)     # No -> exits cleanly
        rc, _ = sess.wait_exit()
        assert rc == 0

        # 2) Wide screen (100x24) -> ^D opens vertical split, flip H/V, open f2, close active safely
        sess = PtySession([f1], env=env, rows=24, cols=100)
        sess.read_some(0.35)
        sess.send(b"\x04", wait=0.25)  # Vertical split (Left=one.txt, Right=New Buffer active)
        v_out = strip_ansi(sess.read_some(0.15))
        assert "[Left]" in v_out, f"Vertical split header missing on wide terminal: {v_out!r}"

        # Flip to horizontal via ^D + v, then back to vertical via ^D + v
        sess.send(b"\x04", wait=0.12)
        sess.send(b"v", wait=0.2)
        h_out = strip_ansi(sess.read_some(0.12))
        assert "Horizontal" in h_out, f"Flip to horizontal failed: {h_out!r}"
        sess.send(b"\x04", wait=0.12)
        sess.send(b"v", wait=0.2)
        v2_out = strip_ansi(sess.read_some(0.12))
        assert "Vertical" in v2_out, f"Flip back to vertical failed: {v2_out!r}"

        # Open f2 inside active split pane via ^D + o
        sess.send(b"\x04", wait=0.12)
        sess.send(b"o", wait=0.15)
        sess.send((f2 + "\r").encode(), wait=0.3)
        o_out = strip_ansi(sess.read_some(0.15))
        assert "SECOND_FILE_CONTENT" in o_out, f"Opening file in split pane failed: {o_out!r}"

        # Close active buffer with ^X while split active -> must NOT crash!
        sess.send(b"\x18", wait=0.15)  # Close f2 -> 2 buffers left (New Buffer + f1), split stays valid
        sess.send(b"\x18", wait=0.15)  # Close next buffer -> 1 buffer left, split auto-closes cleanly!
        sess.send(b"\x18", wait=0.05)  # Close final buffer -> exit 0
        rc, _ = sess.wait_exit()
        assert rc == 0


def test_split_view_custom_rebind_in_config():
    with tempfile.TemporaryDirectory() as td:
        env, _, xdg = make_clean_env(td)
        cfgfile = os.path.join(xdg, "lazynano", "lazynanorc")

        # Rebind Split View (row 3 in Shortcuts tab) from ^D -> M-8 in Config Mode
        sess = PtySession(["--config"], env=env)
        sess.read_some(0.35)
        sess.send(b"2", wait=0.12)   # Shortcuts tab
        sess.send(b"j", wait=0.05)   # Row 1: Config Mode
        sess.send(b"j", wait=0.05)   # Row 2: Plugins & Themes
        sess.send(b"j", wait=0.05)   # Row 3: Split View
        sess.send(b"\r", wait=0.12)  # Capture new key
        sess.send(b"\x1b8", wait=0.15)  # Alt+8 (M-8)
        sess.send(b"s", wait=0.2)    # Save
        sess.send(b"q", wait=0.05)   # Close
        rc, _ = sess.wait_exit()
        assert rc == 0
        with open(cfgfile) as f:
            cfg = f.read()
        assert "bind M-8 lazysplit main" in cfg, f"Custom split bind missing in rc: {cfg!r}"

        # Relaunch and press M-8 -> must open Split View and advertise M-8!
        sess = PtySession([], env=env, rows=24, cols=80)
        out0 = strip_ansi(sess.read_some(0.35))
        assert "M-8 Split" in out0, f"Bottom bar did not update to M-8 Split: {out0!r}"
        sess.send(b"\x1b8", wait=0.25)  # M-8 opens split
        out1 = strip_ansi(sess.read_some(0.15))
        assert "Split ON (M-8:" in out1, f"Custom M-8 did not trigger split view: {out1!r}"
        sess.send(b"\x1b8", wait=0.12)
        sess.send(b"c", wait=0.15)      # Close split
        sess.send(b"\x18", wait=0.1)    # Close buf 2
        sess.send(b"\x18", wait=0.05)   # Exit
        rc, _ = sess.wait_exit()
        assert rc == 0


def test_freecursor_up_prunes_ghost_lines_and_softwrap_right():
    with tempfile.TemporaryDirectory() as td:
        env, _, _ = make_clean_env(td)

        # 1) Empty buffer: Down x6 then Up x6 -> ghost lines 2..7 pruned cleanly!
        sess = PtySession([], env=env, rows=24, cols=44)
        sess.read_some(0.35)
        for _ in range(6):
            sess.send(b"\x1b[B", wait=0.04)  # Down
        for _ in range(6):
            sess.send(b"\x1b[A", wait=0.04)  # Up
        sess.send(b"\x03", wait=0.15)  # ^C report cursor position -> must show "line  1/1"!
        out = strip_ansi(sess.read_some(0.15))
        assert re.search(r"line\s+1/1\b", out), f"Ghost lines not pruned on Up! Output: {out!r}"
        sess.send(b"\x18", wait=0.05)  # ^X exits cleanly without prompting
        rc, _ = sess.wait_exit()
        assert rc == 0

        # 2) Existing file: Down x3 + Up x3 keeps file intact and unmodified
        fpath = os.path.join(td, "existing.txt")
        with open(fpath, "w") as f:
            f.write("keep me\n")
        sess = PtySession([fpath], env=env, rows=24, cols=44)
        sess.read_some(0.35)
        for _ in range(3):
            sess.send(b"\x1b[B", wait=0.04)
        for _ in range(3):
            sess.send(b"\x1b[A", wait=0.04)
        sess.send(b"\x18", wait=0.05)  # Must exit immediately (unmodified!)
        rc, _ = sess.wait_exit()
        assert rc == 0
        with open(fpath) as f:
            assert f.read() == "keep me\n"

        # 3) Step Right past softwrap edge on narrow 44-col screen -> no crash
        sess = PtySession([], env=env, rows=24, cols=44)
        sess.read_some(0.35)
        sess.send(b"\x1b[C" * 45, wait=0.2)
        sess.send(b"\x18", wait=0.05)
        rc, _ = sess.wait_exit()
        assert rc == 0


def test_filter_plugin_then_undo_no_crash():
    with tempfile.TemporaryDirectory() as td:
        env, _, _ = make_clean_env(td)
        jfile = os.path.join(td, "undo_filter.json")
        with open(jfile, "w") as f:
            f.write('{"z":1,"a":2}\n')

        sess = PtySession([jfile], env=env)
        sess.read_some(0.35)
        # Make an edit first to populate undo stack, then revert so JSON is valid
        sess.send(b" ", wait=0.06)
        sess.send(b"\x7f", wait=0.06)
        # Run Format JSON plugin via ^S (give python3 -m json.tool time on ARM64)
        sess.send(b"\x13", wait=0.25)
        sess.send(b"j", wait=0.06)
        sess.send(b"j", wait=0.06)
        sess.send(b"\r", wait=0.9)
        # Now press M-U (Undo) twice -> must NOT crash or corrupt buffer!
        sess.send(b"\x1bu", wait=0.18)
        sess.send(b"\x1bu", wait=0.18)
        out = strip_ansi(sess.read_some(0.2))
        assert "Nothing to undo" in out, f"Expected clean empty undo stack after filter: {out!r}"
        sess.send(b"\x1b4", wait=0.05)  # M-4 save & quit
        rc, _ = sess.wait_exit()
        assert rc == 0
        with open(jfile) as f:
            content = f.read()
        assert '"z": 1' in content and '"a": 2' in content


def test_split_sigwinch_resize_and_tiny_term():
    import signal as _sig

    with tempfile.TemporaryDirectory() as td:
        env, _, _ = make_clean_env(td)
        sess = PtySession([], env=env, rows=24, cols=100)
        sess.read_some(0.35)
        sess.send(b"\x04", wait=0.25)  # Open vertical split

        # Shrink to narrow phone size (44x18) -> vertical falls back to horizontal
        fcntl.ioctl(sess.master, termios.TIOCSWINSZ, struct.pack("HHHH", 18, 44, 0, 0))
        os.kill(sess.proc.pid, _sig.SIGWINCH)
        sess.read_some(0.25)

        # Shrink to ultra-tiny (8x20) -> graceful single-pane fallback, no crash
        fcntl.ioctl(sess.master, termios.TIOCSWINSZ, struct.pack("HHHH", 8, 20, 0, 0))
        os.kill(sess.proc.pid, _sig.SIGWINCH)
        sess.read_some(0.25)

        # Restore back to wide (24x100) and close cleanly
        fcntl.ioctl(sess.master, termios.TIOCSWINSZ, struct.pack("HHHH", 24, 100, 0, 0))
        os.kill(sess.proc.pid, _sig.SIGWINCH)
        sess.read_some(0.25)
        sess.send(b"\x04", wait=0.12)
        sess.send(b"c", wait=0.15)
        sess.send(b"\x18", wait=0.1)
        sess.send(b"\x18", wait=0.05)
        rc, _ = sess.wait_exit()
        assert rc == 0


TESTS = [
    test_cli_branding_and_help,
    test_no_welcome_banner,
    test_classic_shortcuts_default,
    test_lazy_autoclose_and_backspace_pair,
    test_duplicate_line_and_undo,
    test_quicksave_exit_and_fastwrite,
    test_lazy_syntax_loading,
    test_config_mode_standalone_and_boot_persistence,
    test_config_mode_live_rebind_and_esc_cancel,
    test_config_mode_conflict_safety_and_tiny_term,
    test_f2_live_config_and_theme_cycling,
    test_termux_compact_profile_on_boot,
    test_unset_autoclose_and_bracketed_paste,
    test_open_outside_home_directory,
    test_ctrl_z_opens_config_mode,
    test_ctrl_s_plugins_filter_and_save_hooks,
    test_add_custom_plugin_with_shortcut,
    test_coding_themes_and_custom_theme_creation,
    test_freecursor_move_without_typing,
    test_narrow_44col_termux_compact_no_collision,
    test_split_view_horizontal_vertical_switch_open_close,
    test_split_view_custom_rebind_in_config,
    test_freecursor_up_prunes_ghost_lines_and_softwrap_right,
    test_filter_plugin_then_undo_no_crash,
    test_split_sigwinch_resize_and_tiny_term,
]


def main():
    failed = 0
    for fn in TESTS:
        t0 = time.monotonic()
        try:
            fn()
            dt = (time.monotonic() - t0) * 1000
            print(f"PASS  {fn.__name__} ({dt:.0f} ms)")
        except Exception as exc:
            failed += 1
            print(f"FAIL  {fn.__name__}: {exc}")
    print(f"\nSummary: {len(TESTS) - failed}/{len(TESTS)} passed")
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
