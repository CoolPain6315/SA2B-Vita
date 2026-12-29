#!/bin/bash
# Renamed translated objects for runtime/native/sa2v_aud2_sj.c (run.cfg audio_sjnat bits; audio-mixfast / srcnat2): the native
# hooks fall back to tsx_X (the translated body) when audio_sjnat=0 or a precondition fails. Run after the lift objects
# exist (build/sa2v-vita/obj), before cmake; CMakeLists.txt links them when build/sa2v-vita/sjnat/tsx_840e60.o exists.
set -e
cd "$(dirname "$0")/../.."
mkdir -p build/sa2v-vita/sjnat
for f in 853275 85328f 8532a5 8532bb 8532cc 853308 85331d 85336e 85337c 853391 8489d0 841460 848da0 840e60; do
  /usr/local/vitasdk/bin/arm-vita-eabi-objcopy --redefine-sym sub_$f=tsx_$f build/sa2v-vita/obj/sub_$f.o build/sa2v-vita/sjnat/tsx_$f.o
done
echo "build/sa2v-vita/sjnat: $(ls build/sa2v-vita/sjnat | wc -l) objects"
