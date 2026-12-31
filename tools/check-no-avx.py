# © 2026 King Ximan. All rights reserved.
# XiWorld for Windows PC: checks that XiWorld.exe runs on PCs with no AVX (Intel Celeron / Pentium Silver,
# older CPUs). Finds every AVX (VEX-encoded) instruction in the exe and names the function it is in, using
# the .pdb beside the exe. The C runtime's own maths and copy functions may use AVX, because they check the
# CPU first; the game's code and the C++ library code built into it may not (XiWorld 1.41 closed at its first
# start on a Celeron N4020 because std::string code compiled for AVX2 was used everywhere).
#
#   python tools/check-no-avx.py path\to\XiWorld.exe      (needs llvm-objdump and llvm-symbolizer)
#
# Exit code 0 = no AVX in the game's own code, 1 = AVX found (listed), 2 = the check could not run.
import os
import re
import shutil
import subprocess
import sys


def tool(name):
    found = shutil.which(name)
    if found:
        return found
    for folder in (r"C:\Program Files\LLVM\bin", "/usr/bin"):
        for candidate in (os.path.join(folder, name + ".exe"), os.path.join(folder, name)):
            if os.path.isfile(candidate):
                return candidate
    return None


# Functions in the game's code, or C++ library templates built into it. Anything else with AVX is the
# C runtime's CPU-checked code (powf, memmove, the STL's __std_* vector routines and the like).
OURS = re.compile(r"^(`?(XiWorld|XiCrash|XiRo|winrt)\b|`?std::|`anonymous namespace'::(?!__std_)|wWinMain|\?\?)")
# Old system instructions that also start with "v" but are not AVX.
NOT_AVX = {"verr", "verw"}


def main():
    if len(sys.argv) != 2:
        print(__doc__ or "usage: check-no-avx.py XiWorld.exe")
        return 2
    exe = sys.argv[1]
    objdump, symbolizer = tool("llvm-objdump"), tool("llvm-symbolizer")
    if not objdump or not symbolizer:
        print("check-no-avx: llvm-objdump / llvm-symbolizer not found")
        return 2
    pdb = os.path.splitext(exe)[0] + ".pdb"
    if not os.path.isfile(pdb):
        print("check-no-avx: no .pdb beside the exe (" + pdb + ")")
        return 2

    dis = subprocess.run([objdump, "-d", "--no-show-raw-insn", exe], capture_output=True, text=True, errors="replace")
    if dis.returncode != 0:
        print("check-no-avx: llvm-objdump failed: " + dis.stderr[:500])
        return 2
    line_re = re.compile(r"^\s*([0-9a-f]+):\s+(v[a-z0-9]+)\b")
    addrs, total = [], 0
    lines = dis.stdout.splitlines()
    where = {}
    for i, line in enumerate(lines):
        m = line_re.match(line)
        if m and m.group(2) not in NOT_AVX:
            addrs.append("0x" + m.group(1))
            where["0x" + m.group(1)] = i
        if line_re.match(line) or re.match(r"^\s*[0-9a-f]+:\s", line):
            total += 1
    print(f"check-no-avx: {total} instructions, {len(addrs)} look like AVX")
    if not addrs:
        return 0

    sym = subprocess.run([symbolizer, "--obj=" + exe, "--functions=linkage", "--no-inlines"],
                         input="\n".join(addrs) + "\n", capture_output=True, text=True, errors="replace")
    names = [l for i, l in enumerate(sym.stdout.split("\n")) if i % 3 == 0][: len(addrs)]
    counts = {}
    for n in names:
        counts[n] = counts.get(n, 0) + 1
    # MSVC keeps switch jump tables inside the code. Their bytes can decode as a VEX instruction next to
    # "<unknown>" lines; such hits are data, not instructions the CPU runs, so they are left out.
    def data(a):
        i = where[a]
        return any("<unknown>" in l for l in lines[max(0, i - 3): i + 4])
    skipped = [a for a, n in zip(addrs, names) if OURS.match(n) and data(a)]
    if skipped:
        print(f"check-no-avx: {len(skipped)} hit(s) in game code sit in a jump table (data), left out")
    keep = [(a, n) for a, n in zip(addrs, names) if a not in skipped]
    addrs, names = [a for a, _ in keep], [n for _, n in keep]
    counts = {}
    for n in names:
        counts[n] = counts.get(n, 0) + 1
    bad = {n: c for n, c in counts.items() if OURS.match(n)}
    for n, c in sorted(counts.items(), key=lambda kv: -kv[1]):
        print(f"  {'GAME CODE ' if n in bad else 'runtime   '}{c:5d}  {n[:160]}")
    # For game code, show each instruction with the lines around it, so a real AVX instruction can be told
    # from bytes that only decode as one (a jump table or other data inside the code).
    for a, n in zip(addrs, names):
        if n in bad:
            i = where[a]
            print(f"  -- {n[:80]} at {a}:")
            for l in lines[max(0, i - 4): i + 5]:
                print("     " + l.strip()[:120])
    if bad:
        print(f"check-no-avx: FAIL - AVX in {len(bad)} game / C++ library function(s); this exe would close on PCs with no AVX")
        return 1
    print("check-no-avx: PASS - AVX only in C runtime code that checks the CPU first")
    return 0


if __name__ == "__main__":
    sys.exit(main())
