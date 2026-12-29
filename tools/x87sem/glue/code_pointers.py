"""Function entries reachable only through pointers (vtables, callbacks, jump tables of functions): every aligned
dword in the PE's data sections that points into .text at a plausible function start (the byte before it is
padding or a return, or the address is 16-aligned). Prints one 0xVA per line.
Usage: python3 -I code_pointers.py EXE [KNOWN.txt] [--all-relocs]   (KNOWN: addresses to leave out)
--all-relocs: every relocated address inside .text, without the function-start test: this adds switch jump-table
labels, which the lifter otherwise reaches only as jumps into the middle of a function (each becomes an entry)."""
import struct, sys
b = open([x for x in sys.argv[1:] if x != '--all-relocs'][0], 'rb').read()
ALL = '--all-relocs' in sys.argv; args = [x for x in sys.argv[1:] if x != '--all-relocs']
known = {int(x, 16) for x in open(args[1]).read().split()} if len(args) > 1 else set()
lf = struct.unpack_from('<I', b, 0x3C)[0]; nsec = struct.unpack_from('<H', b, lf + 6)[0]
optsz = struct.unpack_from('<H', b, lf + 20)[0]; base = struct.unpack_from('<I', b, lf + 52)[0]
secs = []
for i in range(nsec):
    o = lf + 24 + optsz + 40 * i
    name = b[o:o + 8].rstrip(b'\0').decode(errors='replace')
    vsize, va, raw, ptr, ch = struct.unpack_from('<IIII', b, o + 8) + (struct.unpack_from('<I', b, o + 36)[0],)
    secs.append((name, base + va, vsize, raw, ptr, ch))
text = next(s for s in secs if s[5] & 0x20000000)           # executable
tlo, thi = text[1], text[1] + min(text[2], text[3])
def tbyte(va): return b[text[4] + va - text[1]]
out = set()
def plausible(v):
    return v % 16 == 0 or tbyte(v - 1) in (0xCC, 0x90, 0xC3) or (v - 3 >= tlo and tbyte(v - 3) == 0xC2)
# every absolute address the image holds is listed in its base relocations (.reloc): this also finds function
# pointers stored by code (`mov [esp+40h], offset WndProc`), not only those in data sections
rel_rva, rel_size = struct.unpack_from('<II', b, lf + 24 + 96 + 5 * 8)
def va2off(v):
    for name, sva, vsize, raw, ptr, ch in secs:
        if sva <= v < sva + raw: return ptr + v - sva
r = va2off(base + rel_rva); end = r + rel_size
while r < end:
    page, blk = struct.unpack_from('<II', b, r)
    if blk < 8: break
    for k in range((blk - 8) // 2):
        e = struct.unpack_from('<H', b, r + 8 + 2 * k)[0]
        if e >> 12 == 3:
            o = va2off(base + page + (e & 0xFFF))
            if o is not None:
                v = struct.unpack_from('<I', b, o)[0]
                if tlo <= v < thi and v not in known and (ALL or plausible(v)): out.add(v)
    r += blk
for name, va, vsize, raw, ptr, ch in secs:
    if ch & 0x20000000 or not raw: continue
    for off in range(0, min(raw, vsize or raw) - 3, 4):
        v = struct.unpack_from('<I', b, ptr + off)[0]
        if tlo <= v < thi and v not in known:
            if v % 16 == 0 or tbyte(v - 1) in (0xCC, 0x90, 0xC3) or (v - 3 >= tlo and tbyte(v - 3) == 0xC2):
                out.add(v)
print('\n'.join(hex(v) for v in sorted(out)))
