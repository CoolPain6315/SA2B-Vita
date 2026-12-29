#!/bin/bash
# build + upload the eboot of SAVP00011 (quit the app first; never while it runs)
cd "$(dirname "$0")/../.."
export VITASDK=/usr/local/vitasdk PATH=/usr/local/vitasdk/bin:$PATH
tools/x87sem/glue/link_all.sh vita build/link-all-vita || exit 1   # whole program: archive + table
PAD=${SA2V_PAD:-1}
for try in 1 2 3 4 5 6 7 8; do
  cmake -S poc/sa2v-vita -B build/sa2v-vita/cmake -DSA2V_PAD=$PAD >/dev/null
  if [ $try = 1 ]; then tools/timed link "sa2v-vita link" -- make -C build/sa2v-vita/cmake -j3 > build/sa2v-vita/make.log 2>&1; else make -C build/sa2v-vita/cmake -j3 > build/sa2v-vita/make.log 2>&1; fi
  if grep -q "overlaps" build/sa2v-vita/make.log; then PAD=$((PAD + 1500)); echo "segment overlap: retrying with text pad $PAD"; continue; fi
  break
done
grep -E "error|undefined|multiple" build/sa2v-vita/make.log | head
ls -la build/sa2v-vita/cmake/eboot.bin
python3 tools/vita.py quit SAVP00011 >/dev/null 2>&1
tools/timed deploy "SAVP00011 eboot upload" -- python3 tools/vita.py put build/sa2v-vita/cmake/eboot.bin ux0:/app/SAVP00011/eboot.bin
