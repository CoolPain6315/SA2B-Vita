#!/bin/bash
# pt1204 boot fix: host scenarios for the persisted game tree index (vfs_index_refresh). Usage: test_vfs_index.sh DRIVER (built from test_vfs_index.c).
set -u; D="$1"; T="$(mktemp -d)"; G="$T/game"; fail=0; n=0
ok() { n=$((n+1)); if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; fail=$((fail+1)); fi; }
mkdir -p "$G/resource/gd_PC/event" "$G/resource/gd_PC/SOC"; for i in $(seq 1 30); do echo x > "$G/resource/gd_PC/event/e$i.prs"; done; echo y > "$G/resource/gd_PC/SOC/a.pak"
o=$("$D" "$G" 1 resource/gd_PC/SOC/a.pak); ok "boot 1 (no saved index): full listing, saved" '[[ "$o" == *"no usable saved index"* && "$o" == *"VFSINDEX saved"* && "$o" == *"a.pak found"* ]]'
o=$("$D" "$G" 1 resource/gd_PC/SOC/a.pak resource/gd_PC/SOC/none.pak); ok "boot 2: loaded, time check 0 changed, NO listing" '[[ "$o" == *"loaded from the card"* && "$o" == *"0 of"*"directories changed"* && "$o" != *"VFSINDEX built"* ]]'
ok "boot 2: lookups (found / missing)" '[[ "$o" == *"a.pak found"* && "$o" == *"none.pak missing"* ]]'
o=$("$D" "$G" 2); ok "mode 2 (pu22): always lists again" '[[ "$o" == *"VFSINDEX built"* && "$o" == *"refresh listing matches"* ]]'
sleep 1.1; echo z > "$G/resource/gd_PC/event/new.prs"
o=$("$D" "$G" 1 resource/gd_PC/event/new.prs); ok "file added (shallow dir): the stamps reject the saved index, full listing + save" '[[ "$o" == *"no usable saved index"* && "$o" == *"VFSINDEX built"* && "$o" == *"VFSINDEX saved"* ]]'
ok "file added: found this boot (stat fallback)" '[[ "$o" == *"new.prs found"* ]]'
o=$("$D" "$G" 1 resource/gd_PC/event/new.prs); ok "next boot: index current again, no listing, found" '[[ "$o" == *"0 of"* && "$o" != *"VFSINDEX built"* && "$o" == *"new.prs found"* ]]'
# a directory beyond the 12 stamped ones: only the time check sees the change
for i in $(seq 1 14); do mkdir -p "$G/resource/gd_PC/d$i"; done; mkdir -p "$G/resource/gd_PC/d14/deep"; echo 1 > "$G/resource/gd_PC/d14/deep/k.bin"
"$D" "$G" 1 >/dev/null; "$D" "$G" 1 >/dev/null; sleep 1.1; echo 2 > "$G/resource/gd_PC/d14/deep/k2.bin"
o=$("$D" "$G" 1 resource/gd_PC/d14/deep/k2.bin); ok "file added (deep dir): time check finds it, listing + save" '[[ "$o" == *"loaded from the card"* && "$o" == *"1 of"*"changed, first "*"d14/deep"* && "$o" == *"VFSINDEX built"* && "$o" == *"saved for the next boot"* && "$o" == *"k2.bin found"* ]]'
o=$("$D" "$G" 1 resource/gd_PC/d14/deep/k2.bin); ok "next boot after the deep change: 0 changed, found" '[[ "$o" == *"0 of"* && "$o" != *"VFSINDEX built"* && "$o" == *"k2.bin found"* ]]'
# a card whose directory times do not move: add a file, put the old time back
t=$(stat -f %m "$G/resource/gd_PC/SOC"); sleep 1.1; echo q > "$G/resource/gd_PC/SOC/b.pak"; touch -t "$(date -r "$t" +%Y%m%d%H%M.%S)" "$G/resource/gd_PC/SOC"
o=$("$D" "$G" 1 resource/gd_PC/SOC/b.pak); ok "times blind: 0 changed but the new file is found, index deleted" '[[ "$o" == *"0 of"* && "$o" == *"b.pak found"* && "$o" == *"VFSINDEX stale"* && ! -f "$T/vfsindex.bin" ]]'
o=$("$D" "$G" 1 resource/gd_PC/SOC/b.pak); ok "after stale: full listing again, found" '[[ "$o" == *"no usable saved index"* && "$o" == *"b.pak found"* ]]'
o=$("$D" "$G" 0 resource/gd_PC/SOC/b.pak); ok "mode 0: no check" '[[ "$o" == *"mode 0"* && "$o" == *"b.pak found"* ]]'
# a file replaced in place (no directory time moves): the open uses the file's own size, not the saved index's (songs that never looped, 2026-12-07)
"$D" "$G" 1 >/dev/null; printf '123456789' > "$G/resource/gd_PC/SOC/a.pak"
o=$("$D" "$G" 1 resource/gd_PC/SOC/a.pak); ok "replaced in place: index loaded, 0 changed, the open gives the real size" '[[ "$o" == *"loaded from the card"* && "$o" == *"0 of"* && "$o" == *"a.pak open size 9"* && "$o" == *"VFSINDEX old size"* ]]'
echo "test_vfs_index: $n checks, $fail failed"; [ $fail = 0 ]
