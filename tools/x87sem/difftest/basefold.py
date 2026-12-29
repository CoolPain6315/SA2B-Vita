#!/usr/bin/env python3
"""Address form for x86c-generated native bodies (runtime/native/sa2v_native_*.c), applied by the *_native_gen.sh scripts
after generation (2026-10-24, hot-natives work; PERFORMANCE.md "Hot natives").

x86c writes a guest address REG + c as `g + (uint32_t)(REG + 0xcu)`. GCC folds that into g + (REG + c) with the sum as
one opaque value, so two frame slots [esp + 14h] and [esp + 18h] look like unrelated pointers: every float the guest
stores and reloads through its frame (fstp/fld pairs) is reloaded from memory after each other store. Written as
`(gp(g, REG) + 0xc)`, with gp an always-inline g + REG, the base pointer is one value per register value and the
offsets are constants, so the compiler tells the slots apart (store-to-load forwarding; Vita static size -8 % on the
ninja2 batch). The machine address is the same: on the Vita pointers are 32 bits and both forms wrap mod 2^32; on the
host (difftests) they differ only for REG + c outside [0, 2^32), which no valid guest access does.

Usage: basefold.py FILE MARKER   rewrites FILE in place after the first line containing MARKER."""
import re
import sys

REG = r"(eax|ecx|edx|ebx|ebp|esi|edi|esp)"


def fold(s):
    def rep(m):
        r, n = m.group(1), int(m.group(2), 16)
        if n >= 0x80000000:
            return f"(gp(g, {r}) - 0x{(1 << 32) - n:x})"
        return f"(gp(g, {r}) + 0x{n:x})"
    k = [0, 0, 0]
    s, k[0] = re.subn(r"g \+ \(uint32_t\)\(" + REG + r" \+ 0x([0-9a-f]+)u\)", rep, s)
    s, k[1] = re.subn(r"g \+ \(uint32_t\)\(" + REG + r"\)", r"gp(g, \1)", s)
    s, k[2] = re.subn(r"(wr32|rd32)\(g \+ esp([,)])", r"\1(gp(g, esp)\2", s)
    return s, k


if __name__ == "__main__":
    path, marker = sys.argv[1], sys.argv[2]
    src = open(path).read()
    i = src.index(marker)
    body, k = fold(src[i:])
    open(path, "w").write(src[:i] + body)
    print(f"basefold {path}: {k[0]} offset, {k[1]} plain, {k[2]} push/pop addresses", file=sys.stderr)
