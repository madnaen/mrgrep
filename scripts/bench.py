#!/usr/bin/env python3
import shutil
import subprocess
import time

TARGET = "src/main.mr"
HEX_PAT = "77616c6b5f646972"  # "walk_dir"
RUNS = 20

candidates = [
    ("mrgrep", ["./mrgrep", "--no-color", "walk_dir", TARGET]),
    ("mrgrep -x", ["./mrgrep", "-x", HEX_PAT, TARGET]),
    ("mora-grep", ["./mora-grep", "--no-color", "walk_dir", TARGET]),
    ("bgrep", ["bgrep", HEX_PAT, TARGET]),
    ("egrep", ["egrep", "walk_dir", TARGET]),
    ("grep", ["grep", "walk_dir", TARGET]),
    ("fgrep", ["fgrep", "walk_dir", TARGET]),
    ("ripgrep", ["rg", "walk_dir", TARGET]),
    ("ugrep", ["ugrep", "--color=never", "walk_dir", TARGET]),
    ("git grep", ["git", "grep", "--no-color", "walk_dir", "--", TARGET]),
    ("ag", ["ag", "--nocolor", "walk_dir", TARGET]),
]

tools = [(n, c) for n, c in candidates if shutil.which(c[0])]

print(f"Benchmarking on {TARGET} (warmed up, avg of {RUNS} runs):")
results = []
for name, cmd in tools:
    subprocess.run(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    t0 = time.perf_counter()
    for _ in range(RUNS):
        subprocess.run(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    dt = (time.perf_counter() - t0) / RUNS * 1000
    results.append((dt, name))

results.sort()
for i, (dt, name) in enumerate(results, 1):
    print(f"  {i:2d}. {name:10s}: {dt:.2f} ms / run")
