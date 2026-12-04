"""Compile and run the actual FOLLOW bench core against deterministic fake hardware.

Use --cxx /path/to/g++ or clang++, or a local Zig installation. Nothing is installed
automatically. On this workstation the ignored .build/host-tools holds Zig 0.15.2.
"""
from pathlib import Path
import argparse
import os
import shutil
import subprocess


def main():
    root = Path(__file__).resolve().parents[1]
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cxx", help="Path to g++, clang++, or Zig")
    args = parser.parse_args()
    compiler = args.cxx or shutil.which("clang++") or shutil.which("g++")
    if not compiler:
        candidates = [root / ".build/host-tools/ziglang/zig.exe", root / ".build/host-tools/ziglang/zig"]
        compiler = next((str(p) for p in candidates if p.is_file()), None)
    if not compiler:
        parser.error("No host compiler found; supply --cxx or install a local Zig compiler under .build/host-tools")
    build = root / ".build/follow-bench-host"
    build.mkdir(parents=True, exist_ok=True)
    exe = build / ("follow_bench_host.exe" if os.name == "nt" else "follow_bench_host")
    env = os.environ.copy()
    env["ZIG_GLOBAL_CACHE_DIR"] = str(build / "zig-global-cache")
    env["ZIG_LOCAL_CACHE_DIR"] = str(build / "zig-local-cache")
    is_zig = Path(compiler).stem.lower() == "zig"
    subprocess.run([compiler, "version" if is_zig else "--version"], check=True, env=env)
    command = [compiler]
    if is_zig:
        command.append("c++")
    command += ["-std=c++17", "-Wall", "-Wextra", "-Werror", "-O1",
                "-I" + str(root / "ino/StimulusJimulusFollowBench"),
                str(root / "tests/follow_bench_host.cpp"), "-o", str(exe)]
    print("Compile:", subprocess.list2cmdline(command), flush=True)
    subprocess.run(command, check=True, cwd=root, env=env)
    subprocess.run([str(exe)], check=True, cwd=root, env=env)


if __name__ == "__main__":
    main()
