#!/bin/bash
# Overnight perf build in THIS worktree with a LOCAL build dir (never under build/sa2v-vita, which is a symlink into the main checkout).
# usage: ov_build.sh NAME MODE TAG [extra cmake args]     MODE = rel (PGO use + tx600e + layout3d + LTO) | pgo-fast (PGO use + layout3d, no LTO: ~45s incr) | gen (PGO generate) | dev (non-LTO, no PGO)
set -e
cd "$(dirname "$0")/../.."; W=$PWD; M="/Users/jamal/Sonic Adventure 2 PS Vita"; D=/Users/jamal/sa2v-dwalk/build/pgo
[ -s build/sa2v-vita/wsk/wsk_780870.o ] && [ -s build/sa2v-vita/chs/sba_75bd80.o ] && [ -s build/sa2v-vita/chs/chs_676a60.o ] || bash tools/vita_fsk_obj.sh || { echo "REFUSING: wsk_780870.o / sba_75bd80.o / chs_676a60.o missing (Chaos 0 draw filter, Super Shadow spear look, stage card below the emerald counter; tools/vita_fsk_obj.sh)"; exit 3; }   # 2026-11-16: CMake skips it silently
NAME=$1; MODE=$2; TAG=$3; shift 3
export VITASDK=/usr/local/vitasdk PATH=/usr/local/vitasdk/bin:$PATH CCACHE_BASEDIR=/Users/jamal CCACHE_NOHASHDIR=1
B=build/ov-$NAME; CCL="${SA2V_CCL:-$HOME/bin/ccache}"   # SA2V_CCL=tools/pgo_alias_cc.sh: reuse another worktree's PGO profile
# 2026-11-23 build speed: the LTRANS cache is keyed by the content of each partition, so one directory per MODE is shared by every NAME/worktree
# (a new NAME used to start with an empty cache = full LTRANS, ~1000 CPU-s). SA2V_LTOC_PER_NAME=1 restores the old per-NAME directory.
if [ "${SA2V_LTOC_PER_NAME:-0}" = 1 ]; then LTOC="$HOME/.cache/sa2v-ltoc-ov-$NAME"; else LTOC="${SA2V_LTOC_DIR:-$HOME/.cache/sa2v-ltoc-shared-$MODE}"; fi
if [ "$MODE" = rel ]; then
  export CCACHE_DISABLE=1
  LN=${SA2V_LINK_NAME:-build/link-vita-pgotx600e-k2}; FLAGS=-flto=4
  LTO_THRESH=""
  if [ "${SA2V_LTO_STABLE_THRESH:-0}" = 1 ]; then
    [ -n "${SA2V_LTOC_DIR:-}" ] || [ "${SA2V_LTOC_PER_NAME:-0}" = 1 ] || LTOC="$HOME/.cache/sa2v-ltoc-shared-rel-iter"
    LTO_THRESH="--param=hot-bb-count-ws-permille=0"
  fi
  mkdir -p "$LTOC"   # -k2 = pgotx600e + tools/vita/required_seeds.txt (rel44..rel56 used the seedless table: Chao Karate trap)
  LF="-Wl,-z,nocopyreloc -ffunction-sections ${LTO_THRESH} ${SA2V_LD_EXTRA:-} -flto-partition=cache -flto-incremental=$LTOC"
  ARGS=(-DSA2V_PGO=use -DSA2V_PGO_DIR=${SA2V_PGO_DIR:-/Users/jamal/sa2v-cri-clean/build/ov-profile-7} -DSA2V_FUNC_SECTIONS=ON -DSA2V_LAYOUT_SCRIPT=${SA2V_LAYOUT:-$D/layout3d.ld} -DSA2V_MOVIE_DIAG=ON -DSA2V_MOVIE_NATIVE=ON -DSA2V_PAD_EXTRA=${SA2V_PAD_EXTRA:-6000})
elif [ "$MODE" = pgo-fast ]; then
  export CCACHE_DISABLE=1
  LN=${SA2V_LINK_NAME:-build/link-vita-pgotx600e-k2}; FLAGS=""
  LF="-Wl,-z,nocopyreloc -ffunction-sections ${SA2V_LD_EXTRA:-}"
  ARGS=(-DSA2V_PGO=use -DSA2V_PGO_DIR=${SA2V_PGO_DIR:-/Users/jamal/sa2v-cri-clean/build/ov-profile-7} -DSA2V_FUNC_SECTIONS=ON -DSA2V_LAYOUT_SCRIPT=${SA2V_LAYOUT:-$D/layout3d.ld} -DSA2V_MOVIE_DIAG=ON -DSA2V_MOVIE_NATIVE=ON -DSA2V_PAD_EXTRA=${SA2V_PAD_EXTRA:-6000})
elif [ "$MODE" = gen ]; then   # PGO generate (instrumented natives; run with run.cfg pgo_dump=1, merge with tools/pgo_merge.sh)
  export CCACHE_DISABLE=1
  LN=${SA2V_LINK_NAME:-build/link-vita-pgotx600e-k2}; FLAGS=-flto=4; mkdir -p "$LTOC"
  LF="-Wl,-z,nocopyreloc -flto-partition=cache -flto-incremental=$LTOC"
  ARGS=(-DSA2V_PGO=generate -DSA2V_MOVIE_DIAG=ON -DSA2V_MOVIE_NATIVE=ON -DSA2V_PAD_EXTRA=${SA2V_PAD_EXTRA:-6000})
else
  LN=${SA2V_LINK_NAME:-build/link-vita-clean-22823}; FLAGS=""; LF="-Wl,-z,nocopyreloc"
  ARGS=(-DSA2V_PAD_EXTRA=${SA2V_PAD_EXTRA:-10000})
fi
# 2026-11-15: PGO .gcda names encode the worktree path (CMakeFiles#sa2v_game.dir#Users#jamal#<worktree>#runtime#...). A profile
# recorded in another worktree is silently ignored (-fprofile-partial-training): rel44..rel79 shipped with no PGO, -15-20 % fps.
if [ "$MODE" = rel ] || [ "$MODE" = pgo-fast ]; then
  PD=${SA2V_PGO_DIR:-/Users/jamal/sa2v-cri-clean/build/ov-profile-7}; WT=$(echo "${SA2V_PGO_FROM:-$W}" | tr '/' '#')   # SA2V_PGO_FROM: tools/pgo_shadow.sh build
  ls "$PD" "$PD"/CMakeFiles/sa2v_game.dir"$W"/runtime 2>/dev/null | grep -q -- "${WT}#runtime#\|^native$\|^d3d9$" || { echo "ERROR: PGO profile $PD has no .gcda for this worktree ($W): the build would get no PGO. Use a profile recorded here or a path-renamed copy." >&2; exit 5; }
fi
# every jump-table label in tools/vita/required_seeds.txt must have a dispatch row, or the game stops with "TRAP glue: jump to
# 0xX: no translated function there" (playtest 2026-11-13: Chao Karate, label 0x53fffb of the native-replaced 0x53fcf0). SA2V_SEED_CHECK=0 skips.
if [ "${SA2V_SEED_CHECK:-1}" != 0 ]; then python3 -I tools/vita/check_seeds.py $LN/table.c || { [ "$MODE" = dev ] && echo "WARNING: dev build with a seedless link table" >&2 || exit 4; }; fi
[ -f $B/CMakeCache.txt ] || cmake -S poc/sa2v-vita -B $B -DCMAKE_TOOLCHAIN_FILE=$VITASDK/share/vita.toolchain.cmake -DCMAKE_C_FLAGS=$FLAGS -DSA2V_LINK_DIR=$LN -DSA2V_PAD=8192 > $B.cfg.log 2>&1
cmake "${ARGS[@]}" -DSA2V_TICKPROF=OFF -DSA2V_STRIP_PROF=OFF -DSA2V_CPU_DISPLAY_PROFILE=OFF -DSA2V_BUILD_TAG="$TAG" "$@" -DSA2V_LINK_DIR=$LN -DSA2V_CHAOPRIZE=ON -DCMAKE_C_COMPILER_LAUNCHER="$CCL" -DCMAKE_EXE_LINKER_FLAGS="$LF" $B > /dev/null
rm -f $B/eboot.bin   # 2026-11-17: a failed link must not leave the previous eboot behind (pt50 copied pt49 after an elf-create failure)
/usr/bin/lockf -k /Users/jamal/.sa2v-build.lock "$M"/tools/timed incr-build "ov-$NAME ($MODE) eboot" -- make -C $B -j${SA2V_JOBS:-4} eboot.bin-self > $B.make.log 2>&1 || { grep -m8 -i -E "error|undefined|overlap|Cannot allocate" $B.make.log; tail -3 $B.make.log; exit 1; }
if [ -z "$SA2V_DIAG" ] && strings -a $B/sa2v_game | grep -q -E "TICKPROF|STRIPPROF"; then echo "ERROR: profiler strings in a non-diag build" >&2; exit 3; fi
grep -c "coverage-mismatch\|profile count data file not found" $B.make.log | sed 's/^/pgo warnings: /'
ls -la $B/eboot.bin | awk '{print "eboot", $5, "bytes"}'; shasum -a 256 $B/eboot.bin | cut -c1-64; tail -1 "$M/perf/timings.tsv" | cut -f3,4,5
