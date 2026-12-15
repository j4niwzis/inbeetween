#!/usr/bin/env python3
"""Compare Clang module rebuilds and inspect the two x86-64 kernels on Linux."""
import argparse
import os
from pathlib import Path
import re
from statistics import median
import subprocess
from time import perf_counter

root = Path(__file__).resolve().parents[2]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--std", type=Path, required=True, help="libc++ std.cppm")
parser.add_argument("--cxx", default=os.environ.get("CXX", "clang++"))
parser.add_argument("--runs", type=int, default=7)
args = parser.parse_args()
if args.runs < 1:
    parser.error("Use a positive run count")
out = root / "build/bench-bend"
out.mkdir(parents=True, exist_ok=True)
flags = [args.cxx, "-std=c++26", "-O3", "-stdlib=libc++", "-Wno-reserved-module-identifier",
         "-fprebuilt-module-path=" + str(out)]


def measure(*cmd):
    start = perf_counter()
    # wait4 reports the peak for this specific invocation, unlike RUSAGE_CHILDREN.
    with subprocess.Popen([*flags, *cmd]) as process:
        _, status, usage = os.wait4(process.pid, 0)
        process.returncode = os.waitstatus_to_exitcode(status)
        if process.returncode:
            raise SystemExit(process.returncode)
    return 1000 * (perf_counter() - start), usage.ru_maxrss / 1024


def interface(name, source):
    return measure("-x", "c++-module", "--precompile", source, "-o", out / (name + ".pcm"))


def rebuild(name, source):
    elapsed, peak = interface(name, source)
    codegen, rss = measure("-c", out / (name + ".pcm"), "-o", out / (name + ".o"))
    return elapsed + codegen, max(peak, rss)


print(subprocess.check_output([args.cxx, "--version"], text=True).splitlines()[0], flush=True)
interface("std", args.std)
for module in ("graph", "math", "time"):
    interface("inbetween." + module, root / "src" / (module + ".cc"))
ms, mib = rebuild("inbetween.expression", root / "src/expression.cc")
print(f"expression library (once) {ms:.1f} ms, {mib:.1f} MiB", flush=True)
cases = [("bench.direct", root / "tools/bench/direct.cc"),
         ("inbetween.bend", root / "src/bend.cc")]
rows = {name: [] for name, _ in cases}
for n in range(args.runs + 1):
    for name, src in cases:
        timing = rebuild(name, src)
        if n:
            rows[name].append(timing)
    cases.reverse()
for name, data in rows.items():
    ms, mib = zip(*data)
    print(f"{name} median of {args.runs}: {median(ms):.1f} ms, peak RSS {median(mib):.1f} MiB")
assembly = out / "probe.s"
measure("-S", "-masm=intel", root / "tools/bench/probe.cc", "-o", assembly)
text = assembly.read_text()
for symbol in ("direct_bend", "compiled_bend"):
    start = text.index(symbol + ":")
    body = text[start:text.index(".Lfunc_end", start)]
    ops = re.findall(r"^\t([a-z][a-z0-9]*)\b", body, re.M)
    if not ops:
        raise SystemExit("Unrecognized Clang assembly")
    print(f"{symbol}: {len(ops)} instructions, {sum(x.startswith('call') for x in ops)} calls,"
          f" {sum(x.startswith('j') for x in ops)} jumps")
print(assembly)
ms, mib = measure("-S", "-masm=intel", root / "tools/bench/chain.cc", "-o", out / "chain.s")
print(f"256 dependent calls (single consumer compile) {ms:.1f} ms, {mib:.1f} MiB")
