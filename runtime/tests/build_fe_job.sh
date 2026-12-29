#!/bin/bash
# Builds tests/test_fe_job.c (native-mt L2 piece A) without a Makefile rule (the Makefile is piece B's during the split).
# usage (from runtime/): tests/build_fe_job.sh asan|tsan      -> build/test_fe_job | build/tsan_fe_job
# Source list = the one of build/test_packet ($(SRCS) $(HOSTP)); objects are cached in build/fejob_<kind>, sa2v_d3d9.c and the
# test are always rebuilt. X87INC=<dir with offsets_host.h> overrides ../build/x87sem. Run under the build lock + tools/timed.
set -e
kind=${1:-asan}; x87=${X87INC:-../build/x87sem}
if [ "$kind" = tsan ]; then san="-fsanitize=thread"; out=build/tsan_fe_job; else san="-fsanitize=address,undefined"; out=build/test_fe_job; fi
inc="-Iimports -Icrt -Isched -Ifiles -Icom -Iwindow -Iinput -Iplatform -I$x87 -Iaudio -Id3d9 -Igxm -Inative"
flags="-std=c99 -Wall -Wextra -Wno-unused-function -g -O1 $san -pthread $inc"
srcs=$(make -n -B build/test_packet 2>/dev/null | tail -1 | tr ' ' '\n' | grep '\.c$' | grep -v tests/test_packet.c)
od=build/fejob_$kind; mkdir -p $od
obj() { echo $od/$(echo $1 | tr '/' '_' | sed 's/\.c$/.o/'); }
n=0
for f in $srcs; do
    o=$(obj $f)
    if [ ! -f $o ] || [ $f -nt $o ] || [ d3d9/sa2v_d3d9.h -nt $o ]; then cc $flags -w -c $f -o $o & n=$((n + 1)); if [ $n -ge 4 ]; then wait; n=0; fi; fi
done
wait
cc $flags -c d3d9/sa2v_d3d9.c -o $(obj d3d9/sa2v_d3d9.c)
cc $flags -c tests/test_fe_job.c -o $od/tests_test_fe_job.o
cc $flags -c tests/d1_host_stub.c -o $od/tests_d1_host_stub.o   # (native-d2: the suites did not link since D1 landed in sa2v_d3d9.c)
u=""; for s in sa2v_ncx_poison_hit sa2v_ncx_poison_word sa2v_hud_hidden sa2v_movie_native_active sa2v_skinmenu_open sa2v_skinmenu_drawing sa2v_relax_shadow_res sa2v_relax_shadow_res_n sa2v_s2_frame sa2v_d1_wlog sa2v_d1_wsrc sa2v_d1_wv; do u="$u -Wl,-U,_$s"; done
cc $san -pthread $od/*.o $u -o $out
echo "built $out"
