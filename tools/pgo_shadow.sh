#!/bin/bash
# pgo_shadow.sh SHADOW FROM_WORKTREE: a mirror of this worktree that compiles with a PGO profile recorded in FROM_WORKTREE, no retraining.
# Every .c/.h/.inc under runtime/, poc/, tools/, docs-free, is copied with `# 1 "<FROM path>"` in front, so gcc's lineno checksums and static
# functions' profile ids (path based) match the recording; everything else is a symlink. Build there with
#   SA2V_PGO_FROM=FROM SA2V_PGO_HERE=SHADOW SA2V_CCL=$PWD/tools/pgo_alias_cc.sh (object-path half of the same match). Re-run after any source change.
set -e
cd "$(dirname "$0")/.."; W=$PWD; S=$1; O=$2
[ -n "$S" ] && [ -n "$O" ] || { sed -n 2,6p "$0"; exit 2; }
mkdir -p "$S"
for e in $(ls -A "$W"); do
    case $e in runtime|poc|tools|build|.git|core) ;; *) { [ -e "$S/$e" ] || [ -L "$S/$e" ]; } || ln -s "$W/$e" "$S/$e" ;; esac
done
mkdir -p "$S/build"
for e in $(ls -A "$W/build"); do
    case $e in ov-*|bugs*|*.log|jobtwin) ;; *) { [ -e "$S/build/$e" ] || [ -L "$S/build/$e" ]; } || ln -s "$(cd "$W/build" && { [ -L "$e" ] && readlink "$e" || echo "$W/build/$e"; })" "$S/build/$e" ;; esac
done
# SHADOW_HEAD=1: sources come from the committed HEAD, not the working tree (another worker may have edits in flight)
src() { if [ -n "$SHADOW_HEAD" ]; then git -C "$W" show "HEAD:$1"; else cat "$W/$1"; fi; }
n=0
while IFS= read -r f; do
    [ -e "$W/$f" ] || continue   # tracked but missing here (a deleted test binary): skip, not abort
    d=$S/$(dirname "$f"); mkdir -p "$d"
    case $f in
        *.c|*.h|*.inc)
            if ! { printf '# 1 "%s/%s"\n' "$O" "$f"; src "$f"; } | cmp -s - "$S/$f"; then
                { printf '# 1 "%s/%s"\n' "$O" "$f"; src "$f"; } > "$S/$f"; n=$((n+1)); fi
            [ -x "$W/$f" ] && chmod +x "$S/$f" ;;
        *) cmp -s "$W/$f" "$S/$f" 2>/dev/null || cp -p "$W/$f" "$S/$f" ;;
    esac
done < <(cd "$W" && git ls-files runtime poc tools)
echo "shadow $S: $n source files written (profile paths -> $O)"
