#!/bin/bash
# Host harness for the audio_native=2 mixer (the installed audio path) WITHOUT the A2T trace: tools/profile/build_mods.sh's
# mods + the audio redesign natives (aud2 channel, CRI shim, vmsrv, env, sj, native mixer sa2v_aud2_mix.c with
# SA2V_AUD2M_GUEST, source converter) and the renamed translated bodies they wrap (tsx_*). Built for docs/MIXFAST_CHECK.md:
# The CRI shim / envelope native are NOT linked unless A2_SHIM=1: on the host's cooperative scheduler the shim's post_wait
# stalls main (4 frames in 240 s); the mixer hook (sub_833580, audio_native>=2) does not need them. Run with SA2V_AUDIO_NATIVE=2 and SA2V_AUD2M_FAST=0|1|2 (2 = host shadow check, see sa2v_aud2_mix.c aud2m_reverb_shadow).
# Usage: tools/timed incr-build "mixfast host" -- /usr/bin/lockf -k /Users/jamal/.sa2v-build.lock tools/audio/build_mixfast_host.sh
set -e
cd "$(dirname "$0")/../.."
L=build/link-all-host; O=${O:-build/aud-mf}; G=tools/x87sem/glue; mkdir -p $O/rt
WRAPS="bst:434160 bst:4436a0 bst:426760 chs:43d630 chs:459100 chs:43d8e0 chs:672760 chs:676b70 tcd:44c350 skm:44e9c0 skm:43d310 skm:43d240 skm:440ad0 sup:717840 sup:720090 sup:71e300 sup:460260 sup:442cf0 sup:443530 fsk:441ba0 fld:4728b0 fld:43a780 tsx:780310 tsx:4eef90 tsx:47cd60 tsx:4f04b0 tsx:4f0bc0"
for v in 82f6c0 82f7d0 82ff50 82ff80 830260 8302c0 830350 831180 8355b0 83b820 83b8e0 83b9e0 83bc50 83bc80 83bcc0 83bd40 83bdc0 83bec0 83bf00 83bfa0 83c0c0 83c190 83c2b0 83c880 83ca30 83cc00 83ccc0 83f9e0 84c2b0 833580;   # the Vita's aud2 + aud2m + vmsrv + envnat lists
do WRAPS="$WRAPS tsx:$v"; done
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
STATIC="$G/sa2v_glue.c research/OpenSA2/tools/s8/f80_shims_double.c tools/x87sem/runtime/sa2v_x87_rt.c tools/x87sem/difftest/rt_mem.c tools/x87sem/runtime/sa2v_f80_soft.c"
NEWH=$(ls -t $(find runtime $G tools/x87sem/runtime -name '*.h' -not -path '*/tests/*') build/x87sem/offsets_host.h | head -1)
# sa2v_native_snd.c gets SA2V_HAVE_AUD2M (the native render hook at 0x833580)
for S in $RT_SRCS $STATIC; do B=$O/rt/$(echo $S | tr '/' '_').o; [ -f $B ] && [ $B -nt $S ] && [ $B -nt "$NEWH" ] || echo "$S $B"; done | \
  xargs -P4 -n2 sh -c 'D=""; case "$0" in */sa2v_native_snd.c) D=-DSA2V_HAVE_AUD2M;; esac; clang '"$FLAGS"' $D -fno-omit-frame-pointer -c -o "$1" "$0"'
RTO=""; for S in $RT_SRCS $STATIC; do RTO="$RTO $O/rt/$(echo $S | tr '/' '_').o"; done
MODS="sa2v_bootstage sa2v_options sa2v_charsel sa2v_skins sa2v_mods sa2v_menu sa2v_skinmenu sa2v_super sa2v_frameskip sa2v_fastload sa2v_objnat sa2v_camnat"
for m in $MODS; do echo "runtime/native/$m.c $O/$m.o"; done | xargs -P4 -n2 sh -c 'clang '"$FLAGS"' -Wall -Wno-unused-function -c -o "$1" "$0"'
EXO=""
for f in ${A2_SHIM:+shim env} src; do clang $FLAGS -ffp-contract=off -c -o $O/x_aud2_$f.o runtime/native/sa2v_aud2_$f.c; EXO="$EXO $O/x_aud2_$f.o"; done
clang $FLAGS -ffp-contract=off -DSA2V_AUD2M_GUEST=1 $A2_MIXDEF -c -o $O/x_aud2_mix.o runtime/native/sa2v_aud2_mix.c; EXO="$EXO $O/x_aud2_mix.o"
clang $FLAGS -c -o $O/prof_glue.o tools/profile/prof_glue.c
clang -O1 -w -c -o $O/sa2v_prof.o tools/profile/sa2v_prof.c
WO=""; for w in $WRAPS; do WO="$WO $O/${w%%:*}_${w##*:}.o"; done
MO=""; for m in $MODS; do MO="$MO $O/$m.o"; done
clang -o $O/prof_glue $RTO $O/prof_glue.o $O/sa2v_prof.o $MO $EXO $WO $L/table.o $L/libsa2v_lifted.a
echo "built $O/prof_glue"
