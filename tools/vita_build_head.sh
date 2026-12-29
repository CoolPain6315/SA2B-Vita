#!/bin/bash
# Build the committed HEAD in the clean worktree /Users/jamal/sa2v-ab (helpers' uncommitted edits stay out), then copy
# the eboot + ELF into build/sa2v-vita/cmake for tools/vita_deploy.sh.  Objects are shared (symlinked obj dir).
set -e
S="$(cd "$(dirname "$0")/.." && pwd)"; M="${SA2V_MAIN:-$S}"; W=/Users/jamal/sa2v-ab   # SA2V_MAIN: main checkout that owns build/ (shared objects); S = this worktree (source commit)
if [ -n "$(git -C "$W" status --porcelain)" ]; then
  echo "Build checkout has local changes: refusing to overwrite $W"; exit 2
fi
# optional $1 = a commit to build instead of HEAD (bisecting builds); the worktree is left at that commit
# Thumb-2 objects (rc19+): the deployed object set must be folded (tools/fold_thumb.sh) or this links the ARM-mode objects
if [ "$(ls "$M"/build/sa2v-vita/obj-arm-backup 2>/dev/null | grep -c '^sub_')" -lt 2123 ]; then
  echo "WARNING: Thumb objects not folded into build/sa2v-vita/obj (run tools/fold_thumb.sh): this build is ARM-mode, NOT an rc19+ equivalent" >&2
  [ "${SA2V_REQUIRE_THUMB:-0}" = 1 ] && exit 4
fi
cd "$W" && git checkout -q $(cd "$S" && git rev-parse "${1:-HEAD}")
seed_next=build/translate-all/seed_vita.next
cat "$M"/build/translate-all/seed_vita.txt "$S"/tools/vita/required_seeds.txt | sort -u > "$seed_next"
mv "$seed_next" build/translate-all/seed_vita.txt
if [ ! "$M/build/link-vita-min/vas2.txt" -ef "build/link-vita-min/vas2.txt" ]; then
  cp "$M"/build/link-vita-min/vas2.txt build/link-vita-min/
fi
for d in bst cdx fsk chs nsh fld wsk shn xlu walk objnat camnat setnat collnat collresp sjnat skelnat aud2 aud2m vmsrv envnat randnat partnat; do
  mkdir -p "build/sa2v-vita/$d"
  for obj in "$M"/build/sa2v-vita/$d/*.o; do
    [ -e "$obj" ] || continue
    dst="build/sa2v-vita/$d/${obj##*/}"
    [ "$obj" -ef "$dst" ] || cp "$obj" "$dst"
  done
done
export VITASDK=/usr/local/vitasdk PATH=/usr/local/vitasdk/bin:$PATH
SA2V_OBJ_DIR=build/sa2v-vita/obj/ SA2V_TABLE_SEED=build/translate-all/seed_vita.txt "$M"/tools/timed link "head: link" -- tools/x87sem/glue/link_all.sh vita build/link-vita-min > /tmp/wt_link.log 2>&1
# SA2V_CPU_DISPLAY_PROFILE=ON env: display-pass profiler diagnostic build (CPUDISP lines). SA2V_AUD2_TRACE=ON env: the audio trace diagnostic build (the cache keeps options, so always pass it explicitly)
# LTO is the DEFAULT (2026-10-29: LTO won A-B-A-B on both Vitas; a plain run had silently built non-LTO): build in
# build/sa2v-vita/cmake-lto with -flto=4. SA2V_LTO=0 env builds the non-LTO tree build/sa2v-vita/cmake (faster, for experiments).
B=build/sa2v-vita/cmake; [ "${SA2V_LTO:-1}" = 1 ] && B=build/sa2v-vita/cmake-lto
if [ ! -f $B/CMakeCache.txt ]; then
  cmake -S poc/sa2v-vita -B $B -DCMAKE_TOOLCHAIN_FILE=/usr/local/vitasdk/share/vita.toolchain.cmake -DCMAKE_C_FLAGS=-flto=4 -DSA2V_LINK_DIR=build/link-vita-min -DSA2V_PAD=8192 >/dev/null
fi
# Build speed (docs/BUILD_SPEED.md): ccache for the C units (content hash: a file that a checkout touched without changing
# it, or table.c rewritten unchanged, is a cache hit) and, in the LTO tree, GCC 15's LTRANS cache (-flto-incremental:
# partitions whose input is unchanged are reused; eboot byte-identical, VERIFIED md5). SA2V_CCACHE=0 turns both off.
# The LTO cache lives outside the repo (the repo path has spaces, which a linker flag cannot hold); ~250 MB at most
# (GCC default 2048 entries). The launcher and linker flags change only build.make/link.txt: no object is rebuilt.
CCL="$HOME/bin/ccache"; LF="-Wl,-z,nocopyreloc"
if [ "${SA2V_CCACHE:-1}" = 1 ] && [ -x "$CCL" ]; then SPEED=(-DCMAKE_C_COMPILER_LAUNCHER="$CCL"); else SPEED=(-UCMAKE_C_COMPILER_LAUNCHER); fi
if [ "${SA2V_CCACHE:-1}" = 1 ] && [ $B = build/sa2v-vita/cmake-lto ]; then
  mkdir -p "$HOME/.cache/sa2v-lto"; LF="$LF -flto-incremental=$HOME/.cache/sa2v-lto"
fi
SPEED+=(-DCMAKE_EXE_LINKER_FLAGS="$LF")
python3 "$M"/tools/cmake_keep_objs.py save $B   # rebuild only objects whose own flags changed
cmake -DSA2V_AUD2_TRACE=${SA2V_AUD2_TRACE:-OFF} -DSA2V_PAD_EXTRA=${SA2V_PAD_EXTRA:-0} -DSA2V_CPU_DISPLAY_PROFILE=${SA2V_CPU_DISPLAY_PROFILE:-OFF} -DSA2V_CPU_OBJECT_PROFILE=${SA2V_CPU_OBJECT_PROFILE:-OFF} "${SPEED[@]}" $B >/dev/null
python3 "$M"/tools/cmake_keep_objs.py apply $B
if ! "$M"/tools/timed incr-build "head: eboot" -- make -C $B -j4 eboot.bin-self > /tmp/wt_make.log 2>&1; then
  # vita-elf-create needs ~3 KB after segment 0: when .text ends just below the 64 KB boundary, pad once by 8 KB (src/pad.c)
  grep -q "segment 1 overlaps" /tmp/wt_make.log || { tail -5 /tmp/wt_make.log; exit 1; }
  echo "segment overlap: relinking with SA2V_PAD_EXTRA=8192"
  python3 "$M"/tools/cmake_keep_objs.py save $B
  cmake -DSA2V_AUD2_TRACE=${SA2V_AUD2_TRACE:-OFF} -DSA2V_PAD_EXTRA=8192 -DSA2V_CPU_DISPLAY_PROFILE=${SA2V_CPU_DISPLAY_PROFILE:-OFF} -DSA2V_CPU_OBJECT_PROFILE=${SA2V_CPU_OBJECT_PROFILE:-OFF} "${SPEED[@]}" $B >/dev/null
  python3 "$M"/tools/cmake_keep_objs.py apply $B
  "$M"/tools/timed incr-build "head: eboot (padded)" -- make -C $B -j4 eboot.bin-self > /tmp/wt_make.log 2>&1 || { tail -5 /tmp/wt_make.log; exit 1; }
fi
OUT="${SA2V_OUT_DIR:-$M/build/sa2v-vita/cmake}"; mkdir -p "$OUT"   # SA2V_OUT_DIR: copy the result elsewhere (proof runs)
cp $B/eboot.bin $B/sa2v_game "$OUT"/
ls -la "$OUT"/eboot.bin | awk '{print "eboot", $5}'
