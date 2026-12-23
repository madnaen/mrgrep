#!/usr/bin/env python3
import shutil
import subprocess
import time

TARGET = "src/main.mr"
HEX_PAT = "77616c6b5f646972"  # "walk_dir"
RUNS = 20

tools = [
    ("mrgrep", ["./mrgrep", "--no-color", "walk_dir", TARGET]),
    ("mrgrep -x", ["./mrgrep", "-x", HEX_PAT, TARGET]),
]
if shutil.which("./mora-grep"):
    tools.append(("mora-grep", ["./mora-grep", "--no-color", "walk_dir", TARGET]))
if shutil.which("bgrep"):
    tools.append(("bgrep", ["bgrep", HEX_PAT, TARGET]))
if shutil.which("grep"):
    tools.append(("grep", ["grep", "walk_dir", TARGET]))
if shutil.which("rg"):
    tools.append(("ripgrep", ["rg", "walk_dir", TARGET]))

print(f"Benchmarking on {TARGET} (warmed up, avg of {RUNS} runs):")
for name, cmd in tools:
    subprocess.run(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    t0 = time.perf_counter()
    for _ in range(RUNS):
        subprocess.run(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    dt = (time.perf_counter() - t0) / RUNS * 1000
    print(f"  {name:11s}: {dt:.2f} ms / run")
