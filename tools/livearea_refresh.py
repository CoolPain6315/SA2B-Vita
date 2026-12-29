#!/usr/bin/env python3
"""livearea_refresh.py: new pic0 / LiveArea background on the INSTALLED LiveArea package, content-rev bumped.

  python3 -I tools/livearea_refresh.py BASE_SCE_SYS OUT_DIR [--pic0=960x544.png] [--bg=840x500.png] [--rev=N]

BASE_SCE_SYS is the current release sce_sys (~/Downloads/sa2v-release-stage/sce_sys: style a5, content-rev 20, bg.png +
startup.png + settings.png in livearea/contents). Everything is copied to OUT_DIR/sce_sys unchanged except:
  pic0.png                         <- --pic0 (8-bit indexed, tools/make_livearea.py quantiser)
  livearea/contents/bg.png         <- --bg   (same)
  livearea/contents/template.xml   content-rev = --rev, default old + 1 (the Vita only refreshes a LiveArea whose rev changed)
Art is game-derived: inputs and output stay out of git (mockups/*/.gitignore, build/, ~/Downloads)."""
import os, re, shutil, sys
from pathlib import Path

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_livearea as LA   # noqa: E402


def put(src, dst, size):
    w, h, px = LA.read_png(Path(src))
    if (w, h) != size: sys.exit("%s: %dx%d, expected %dx%d" % (src, w, h, size[0], size[1]))
    pal, idx = LA.quantize(w, h, px)
    LA.write_indexed(Path(dst), w, h, pal, idx)
    print("%s <- %s (%d colours)" % (dst, src, len(pal)))


def main():
    a = [x for x in sys.argv[1:] if not x.startswith("--")]
    f = dict(x[2:].split("=", 1) for x in sys.argv[1:] if x.startswith("--") and "=" in x)
    if len(a) != 2: sys.exit(__doc__)
    base, out = Path(os.path.expanduser(a[0])), Path(a[1]) / "sce_sys"
    if out.exists(): sys.exit("%s exists: pick a new OUT_DIR (keep the old package as the rollback)" % out)
    shutil.copytree(base, out, ignore=shutil.ignore_patterns(".DS_Store"))
    if "pic0" in f: put(f["pic0"], out / "pic0.png", (960, 544))
    if "bg" in f: put(f["bg"], out / "livearea/contents/bg.png", (840, 500))
    t = out / "livearea/contents/template.xml"; x = t.read_text()
    m = re.search(r'content-rev="(\d+)"', x)
    if not m: sys.exit("template.xml has no content-rev")
    rev = int(f.get("rev", int(m.group(1)) + 1))
    t.write_text(x[:m.start(1)] + str(rev) + x[m.end(1):])
    print("template.xml content-rev %s -> %d" % (m.group(1), rev))


if __name__ == "__main__":
    main()
