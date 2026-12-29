#!/bin/bash
# Host harness WITH the audio validation trace (runtime/native/sa2v_aud2_trace.c; Helper 4, audio redesign).
# = tools/profile/build_mods.sh (same mods, same renames) + the trace's interception: each traced lifted function's
# object is copied with its symbol renamed sub_X -> a2t_X (same length, Mach-O string-table patch) and the trace defines
# sub_X (compiled with -DA2T_W_X); the native 0x8494D0 (sa2v_native_misc.c) gets the same treatment on a copy of its
# runtime object. With A2T_AUD2=1 (and runtime/audio/sa2v_aud2.c + the shim present) the aud2 channel is linked too and
# its sa2v_aud2_post / _post_wait are renamed a2tw_aud2_post* so the trace sees every posted command (-DA2T_W_POST).
# Usage: tools/timed incr-build "aud2 trace host" -- tools/audio/build_host.sh      (O=build/aud-h4 by default)
# Seed once (APFS clones, no disk): mkdir -p build/aud-h4/rt && cp -c build/mods-host/rt/*.o build/aud-h4/rt/
# Extra sources (the shim / mixer of the other helpers): A2T_EXTRA="runtime/native/sa2v_aud2_shim.c ..." (+ their wraps:
# A2T_EXTRA_RENAMES="83b820 ..." renames lifted sub_X -> shm_X for a shim that defines sub_X itself).
set -e
cd "$(dirname "$0")/../.."
L=build/link-all-host; O=${O:-build/aud-h4}; G=tools/x87sem/glue; mkdir -p $O/rt
WRAPS="bst:434160 bst:4436a0 bst:426760 chs:43d630 chs:459100 chs:43d8e0 chs:672760 chs:676b70 tcd:44c350 skm:44e9c0 skm:43d310 skm:43d240 skm:440ad0 sup:717840 sup:720090 sup:71e300 sup:460260 sup:442cf0 sup:443530 fsk:441ba0 fld:4728b0 fld:43a780 tsx:780310 tsx:4eef90 tsx:47cd60 tsx:4f04b0 tsx:4f0bc0"
TRACED="77f260 8332a0 833280 83cc00 83c6c0 8355b0 83ca30 839590"     # lifted functions the trace intercepts
for v in $TRACED; do WRAPS="$WRAPS a2t:$v"; done
for v in ${A2T_EXTRA_RENAMES:-}; do WRAPS="$WRAPS shm:$v"; done
python3 -I - $O $WRAPS <<'PY'
import sys
o = sys.argv[1]
for w in sys.argv[2:]:
    p, va = w.split(":")
    d = open("build/x87sem/lift/boot_%s.sa2v.host.o" % va, "rb").read()
    a, b = b"\0_sub_%s\0" % va.encode(), b"\0_%s_%s\0" % (p.encode(), va.encode())
    assert d.count(a) == 1, (va, d.count(a))
    open("%s/%s_%s.o" % (o, p, va), "wb").write(d.replace(a, b))
PY
INC=$(find runtime -type d -not -path '*/build*' -not -path '*/tests*' | sed 's/^/-I/' | tr '\n' ' ')
FLAGS="-O1 -w -include build/x87sem/offsets_host.h -Ibuild/x87sem -I$G $INC"
RT_SRCS=$(python3 -I - <<'PY'
import re
mk = open("runtime/Makefile").read().replace("\\\n", " ")
out = []
for var in ("SRCS", "HOSTP", "NATIVE"):
    for m in re.finditer(r"^" + var + r"\s*[:+]=\s*(.*)$", mk, flags=re.M):
        out += ["runtime/" + f for f in m.group(1).split("#")[0].split() if f.endswith(".c")]
print(" ".join(out))
PY
)
TFLAGS=""; for v in $TRACED 8494d0; do TFLAGS="$TFLAGS -DA2T_W_$v"; done
if [ "${A2T_AUD2:-0}" = 1 ]; then
  case " $RT_SRCS " in *" runtime/audio/sa2v_aud2.c "*) ;; *) RT_SRCS="$RT_SRCS runtime/audio/sa2v_aud2.c";; esac
  TFLAGS="$TFLAGS -DA2T_W_POST"
fi
STATIC="$G/sa2v_glue.c research/OpenSA2/tools/s8/f80_shims_double.c tools/x87sem/runtime/sa2v_x87_rt.c tools/x87sem/difftest/rt_mem.c tools/x87sem/runtime/sa2v_f80_soft.c"
NEWH=$(ls -t $(find runtime $G tools/x87sem/runtime -name '*.h' -not -path '*/tests/*') build/x87sem/offsets_host.h | head -1)
for S in $RT_SRCS $STATIC; do B=$O/rt/$(echo $S | tr '/' '_').o; [ -f $B ] && [ $B -nt $S ] && [ $B -nt "$NEWH" ] || echo "$S $B"; done | \
  xargs -P2 -n2 sh -c 'clang '"$FLAGS"' -fno-omit-frame-pointer -c -o "$1" "$0"'
# renamed copies of runtime objects: 0x8494D0 (native) and, with A2T_AUD2=1, the channel's post entries
python3 -I - $O ${A2T_AUD2:-0} <<'PY'
import sys
o, aud2 = sys.argv[1], sys.argv[2] == "1"
def ren(src, dst, pairs):
    d = open(src, "rb").read()
    for a, b in pairs:
        assert len(a) == len(b) and d.count(a) >= 1, (src, a, d.count(a))
        d = d.replace(a, b)
    open(dst, "wb").write(d)
ren(o + "/rt/runtime_native_sa2v_native_misc.c.o", o + "/a2t_native_misc.o", [(b"\0_sub_8494d0\0", b"\0_a2t_8494d0\0")])
if aud2:
    ren(o + "/rt/runtime_audio_sa2v_aud2.c.o", o + "/a2t_aud2.o",
        [(b"\0_sa2v_aud2_post_wait_r\0", b"\0_a2tw_aud2_post_wait_r\0"), (b"\0_sa2v_aud2_post_wait\0", b"\0_a2tw_aud2_post_wait\0"), (b"\0_sa2v_aud2_post\0", b"\0_a2tw_aud2_post\0")])
PY
RTO=""; for S in $RT_SRCS $STATIC; do
  case $S in runtime/native/sa2v_native_misc.c) RTO="$RTO $O/a2t_native_misc.o";;
             runtime/audio/sa2v_aud2.c) [ "${A2T_AUD2:-0}" = 1 ] && RTO="$RTO $O/a2t_aud2.o" || RTO="$RTO $O/rt/runtime_audio_sa2v_aud2.c.o";;
             *) RTO="$RTO $O/rt/$(echo $S | tr '/' '_').o";; esac; done
MODS="sa2v_bootstage sa2v_options sa2v_charsel sa2v_skins sa2v_mods sa2v_menu sa2v_skinmenu sa2v_super sa2v_frameskip sa2v_fastload sa2v_objnat sa2v_camnat"
for m in $MODS; do echo "runtime/native/$m.c $O/$m.o"; done | xargs -P2 -n2 sh -c 'clang '"$FLAGS"' -Wall -Wno-unused-function -c -o "$1" "$0"'
clang $FLAGS -Wall -Wextra -Wno-unused-parameter $TFLAGS -c -o $O/sa2v_aud2_trace.o runtime/native/sa2v_aud2_trace.c
EXO=""; for S in ${A2T_EXTRA:-}; do B=$O/x_$(basename $S .c).o; clang $FLAGS -Wall -c -o $B $S; EXO="$EXO $B"; done
clang $FLAGS -c -o $O/prof_glue.o tools/profile/prof_glue.c
clang -O1 -w -c -o $O/sa2v_prof.o tools/profile/sa2v_prof.c
WO=""; for w in $WRAPS; do WO="$WO $O/${w%%:*}_${w##*:}.o"; done
MO=""; for m in $MODS; do MO="$MO $O/$m.o"; done
# weak references (C __attribute__((weak))) the host does not define: Mach-O needs -U to leave them NULL
WEAKU=""; for w in sa2v_aud2_drain sa2v_aud2_publish sa2v_aud2_done_seq sa2v_aud2_last_seq sa2v_aud2_pending sa2v_audio_vita_streams; do
  case " $RT_SRCS " in *sa2v_aud2.c*) case $w in sa2v_aud2_*) continue;; esac;; esac; WEAKU="$WEAKU -Wl,-U,_$w"; done
clang -o $O/prof_glue $WEAKU $RTO $O/prof_glue.o $O/sa2v_prof.o $MO $O/sa2v_aud2_trace.o $EXO $WO $L/table.o $(tools/x87sem/glue/host_tsx.sh $O/tsx) $L/libsa2v_lifted.a
nm $O/prof_glue | grep -E " [Tt] _(sub|a2t)_(77f260|8332a0|833280|83cc00|83c6c0|8355b0|83ca30|839590|8494d0)$" | sort -k3 | tr '\n' ' '; echo
echo "built $O/prof_glue"
