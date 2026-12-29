#!/bin/bash
# Sound-thread natives (runtime/native/sa2v_native_snd.c) vs the translated guest code on the host (see
# snd_native_diff.c). Usage: snd_native_diff.sh [CASES]. Needs game-files/steam/sonic2app.exe.unpacked.exe (read
# only) and the translated objects (build them with tools/x87sem/glue/build_batch.sh host LIST if missing).
# Then a mutation check: one deliberate change per native must make the test fail.
set -e
cd "$(dirname "$0")/../../.."
O=${SA2V_DT_OUT:-build/x87sem/difftest}/snd_native; mkdir -p $O
L=${SA2V_LIFT_DIR:-build/x87sem/lift}   # SA2V_LIFT_DIR: test against host objects built elsewhere
OBJS=""; for v in 7845c0 7d0a70 841d90 84bda0 84abb0 8494d0 849910 831aa0 832d40 7acde0 841970 832da0 8418b0 84ba80 7bdee0 7a597f; do OBJS="$OBJS $L/boot_$v.sa2v.host.o"; done
REN="-Dsub_7845c0=native_7845c0 -Dsub_7d0a70=native_7d0a70 -Dsub_841d90=native_841d90 -Dsub_84bda0=native_84bda0 -Dsub_84abb0=native_84abb0"
build() {   # build SRC BIN
  clang -O2 -w -Ibuild/x87sem -Iruntime/imports $REN -c "$1" -o $O/native.o
  clang -O1 -w -Ibuild/x87sem tools/x87sem/difftest/snd_native_diff.c $O/native.o $OBJS -o "$2"
}
build runtime/native/sa2v_native_snd.c $O/diff
$O/diff ${1:-3000}
# mutations (each must be caught): the ADX key mask, the producer's block stride, the matrix mixer's silence test,
# the gain ramp's order of operations, the rate stage's FISTP m64 (x86c wrapper)
echo "== mutation check"
i=0
while IFS='|' read -r from to; do
  i=$((i+1))
  sed "s/$from/$to/" runtime/native/sa2v_native_snd.c > $O/mut$i.c
  if cmp -s runtime/native/sa2v_native_snd.c $O/mut$i.c; then echo "mutation $i did not apply"; exit 1; fi
  build $O/mut$i.c $O/mut$i
  if $O/mut$i 400 > $O/mut$i.log 2>&1; then echo "mutation $i ($from -> $to) NOT caught"; exit 1; fi
  echo "mutation $i ($from -> $to) caught: $(grep -m1 differs $O/mut$i.log | cut -c1-110)"
done <<'MUT'
key = (key \* mult + add) \& 0x7FFFu; wr16(G(keyp), key);|key = (key * mult + add) \& 0x3FFFu; wr16(G(keyp), key);
: 0xC000u)|: 0xC004u)
if ((AH(img) \& 0x41) == 0) mixit = 0;|if ((AH(img) \& 0x40) == 0) mixit = 0;
RR(p24, RR(p24, j \* step) + prev) \* a2|RR(p24, j * RR(p24, step + prev)) * a2
? (uint64_t)(int64_t)r :|? (uint64_t)(int64_t)(r + 1) :
MUT
echo "all mutations caught"
