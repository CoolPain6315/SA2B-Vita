#!/usr/bin/env python3
"""OpenSA2's double-mode x87 pass (tools/s8/f80_double.py, GPL-3.0-only, used unchanged) with one extension for
the sa2v semantics: x87 register slots addressed with a run-time element index (physical registers,
state.st.elems[(TOP + i) & 7]) are recognised as x87 slots, as constant-index ones already are. Same CLI.
Only the slot bookkeeping is extended; every rewrite and refusal rule is OpenSA2's."""
import re, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "research/OpenSA2/tools/s8"))
sys.path.insert(0, str(ROOT / "research/OpenSA2/tools/s7"))
import f80_double as F  # noqa: E402

NAME = F.NAME
F.RE_GEP = re.compile(rf"^\s+({NAME}) = getelementptr (?:inbounds |nuw |nusw )*([^,]+), "
                      rf"ptr ({NAME})((?:, i\d+ (?:-?\d+|{NAME}))*)\s*$")


def _index(tok: str) -> int:
    v = tok.split()[1]
    return int(v) if re.fullmatch(r"-?\d+", v) else -1   # a run-time index: never part of an offset


def _slots(self):
    slots = {}
    for l in self.body:
        if m := F.RE_ALLOCA.match(l):
            if m.group(2).strip() in self.stypes:
                slots[m.group(1)] = (m.group(2).strip(), 0)
            continue
        m = F.RE_GEP.match(l)
        if not m:
            continue
        res, ty, base, idx = m.group(1), m.group(2).strip(), m.group(3), m.group(4)
        toks = idx.split(",")[1:] if idx else []
        ids = [_index(x) for x in toks]
        if ty in F.STATE_TYPES and ids[:3] == F.ST_FIELD:
            rest = ids[3:]   # rest[1] is the element index: constant in Remill's code, run-time in sa2v's
            off = (0 if len(rest) in (3, 4) and rest[0] == 0 and rest[2] == 1
                   and rest[3:] in ([], [0]) else
                   rest[4] if len(rest) == 5 and rest[0] == 0 and rest[2] == 1
                   and rest[3] == 0 else None)
            slots[res] = ("st", off)
            continue
        if base not in slots:
            continue
        if any(i == -1 for i in ids):
            slots[res] = (slots[base][0], None)
            continue
        root, off = slots[base]
        if off is None:
            pass
        elif ty in ("%struct.float80_t", "[10 x i8]") and len(ids) == 3 and ids[:2] == [0, 0]:
            off += ids[2]
        elif ty == "[10 x i8]" and len(ids) == 2 and ids[0] == 0:
            off += ids[1]
        elif ty == "i8" and len(ids) == 1:
            off += ids[0]
        elif not all(x == 0 for x in ids) or not (ty in self.stypes or ty == "i8"):
            off = None
        slots[res] = (root, off)
    return slots


F.Fn._slots = _slots
if __name__ == "__main__":
    sys.exit(F.main())
