#!/usr/bin/env python3
"""Interleaved cold-startup latency benchmark: lazynano vs stock GNU nano."""

import fcntl
import os
import pty
import select
import shutil
import statistics
import struct
import subprocess
import sys
import tempfile
import termios
import time

REPO_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LAZYNANO = os.environ.get("LAZYNANO_BIN", os.path.join(REPO_DIR, "src", "lazynano"))
NANO = os.environ.get("NANO_BIN", shutil.which("nano") or "/data/data/com.termux/files/usr/bin/nano")


def run_one(binary, args, env):
    master, slave = pty.openpty()
    fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack("HHHH", 24, 80, 0, 0))
    os.write(master, b"\x18")
    t0 = time.perf_counter()
    proc = subprocess.Popen(
        [binary] + args,
        stdin=slave,
        stdout=slave,
        stderr=slave,
        env=env,
        close_fds=True,
    )
    os.close(slave)

    while proc.poll() is None:
        r, _, _ = select.select([master], [], [], 0.05)
        if r:
            try:
                os.read(master, 8192)
            except OSError:
                break
    t1 = time.perf_counter()
    proc.wait(timeout=3)
    os.close(master)
    return (t1 - t0) * 1000.0


def bench_case(label, args, runs=25):
    with tempfile.TemporaryDirectory() as td:
        env = os.environ.copy()
        env["TERM"] = "xterm-256color"
        env["HOME"] = td
        env["XDG_CONFIG_HOME"] = td

        # Warmup
        run_one(NANO, args, env)
        run_one(LAZYNANO, args, env)

        nano_ms, lazy_ms = [], []
        for i in range(runs):
            if i % 2 == 0:
                nano_ms.append(run_one(NANO, args, env))
                lazy_ms.append(run_one(LAZYNANO, args, env))
            else:
                lazy_ms.append(run_one(LAZYNANO, args, env))
                nano_ms.append(run_one(NANO, args, env))

        n_med = statistics.median(nano_ms)
        l_med = statistics.median(lazy_ms)
        speedup = n_med / l_med if l_med > 0 else 0
        print(f"{label:20s} | nano: {n_med:6.2f} ms | lazynano: {l_med:6.2f} ms | {speedup:.2f}x faster ({n_med - l_med:+.2f} ms)")


def main():
    # Pin to core 0 if taskset exists and not already pinned, to avoid Android big.LITTLE jitter
    if os.environ.get("BENCH_PINNED") != "1" and shutil.which("taskset"):
        env = os.environ.copy()
        env["BENCH_PINNED"] = "1"
        os.execvpe("taskset", ["taskset", "-c", "0", sys.executable, __file__], env)

    with tempfile.TemporaryDirectory() as td:
        cfile = os.path.join(td, "sample.c")
        with open(cfile, "w") as f:
            f.write("#include <stdio.h>\nint main(void) { return 0; }\n")
        pyfile = os.path.join(td, "app.py")
        with open(pyfile, "w") as f:
            f.write("def main():\n    print('hello')\n")
        tfile = os.path.join(td, "notes.txt")
        with open(tfile, "w") as f:
            f.write("hello world\n")

        print(f"Benchmarking {LAZYNANO} vs {NANO} (25 interleaved runs, median wall ms):")
        bench_case("Empty buffer", [])
        bench_case("Plain text (.txt)", [tfile])
        bench_case("C source (.c)", [cfile])
        bench_case("Python (.py)", [pyfile])


if __name__ == "__main__":
    main()
