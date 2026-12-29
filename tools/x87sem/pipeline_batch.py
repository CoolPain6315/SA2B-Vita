#!/usr/bin/env python3
"""tools/x87sem/pipeline.sh for many modules at once (non-speculative builds): the same passes in the same order,
but one Python process runs the Python passes for every module of the batch and each clang step gets the whole
batch in one call. Per module the work is unchanged; what goes away is ~9 process starts per module
(PERFORMANCE.md, "Rebuild speed").

Usage: pipeline_batch.py TARGET OUTDIR IN1.sa2v.ll [IN2.sa2v.ll ...]     (TARGET host | vita)
Writes OUTDIR/<basename of IN without .sa2v.ll>.o for every input that made it through; prints one line per failure.
Intermediates live in a temporary directory that is removed afterwards.

Content-addressed cache (default on; SA2V_OBJ_CACHE=off disables, SA2V_OBJ_CACHE=DIR moves it; default
build/obj-cache). Every step's result is remembered under sha256(pass scripts + the SA2V_* variables they read +
clang identity and arguments + the step's input *content*); the memo points at a content-addressed blob:
  chain   (whole pipeline: input IR + all tools)        -> final object       (nothing re-run at all)
  clean   (preempt, prepass, f80_double, cleanup)       -> clean IR
  round1  (top0_version output -> first clang -O2)      -> round-1 IR         (top0_version always re-runs: ms)
  object  (flags_local; then clang round 2 + -c, which is also memoised on flags_local's output) -> object
"Early cutoff": when a changed pass produces the same IR for a function as before, the steps after it are not
re-run for that function (e.g. a top0_version tweak only recompiles the functions whose IR it actually changed).
Writes are atomic (temporary file + rename). Bump CACHE_SCHEMA if the order of the steps below changes.

Opt-in code-size mode for cold functions (memory work 2026-10-23, tools/mem/text_classes.py; default off, output unchanged):
  SA2V_COLD_LIST=FILE   guest VAs (one hex per line) of functions never seen hot (tools/mem/text_classes.py --cold-out)
  SA2V_COLD_MODE=os     (default) their fast x87 clone (.top0) and, for functions without clones, the function itself are
                        compiled for size (minsize optsize), keeping the TOP == 0 / PC24 facts
  SA2V_COLD_MODE=drop   their wrapper always takes the .generic version, so the .top0 clone is not emitted at all;
                        functions without clones are compiled for size as with "os"
  Correct either way (.generic handles every entry state); only the speed of a cold function that turns out hot changes."""
import contextlib, hashlib, io, os, shutil, subprocess, sys, tempfile, time, types, gzip, re
CACHE_SCHEMA = "1"
TIMES = {}   # seconds per step (printed with SA2V_PB_TIMES=1)

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
T, OUT, INS = sys.argv[1], sys.argv[2], sys.argv[3:]
TF = {"vita": ["-target", "thumbv7a-none-eabihf", "-mcpu=cortex-a9", "-mfpu=neon", "-mfloat-abi=hard",
               "-munaligned-access", "-ffp-contract=off"],
      "host": ["-target", "x86_64-apple-macos13"]}[T]
# SA2V_THUMB=1 (opt-in, default output unchanged): emit Thumb-2 for the Vita. Round 1 rewrites the module triple to
# armv7-unknown-none-eabihf and the final -c honours it, so without this every translated object is ARM-mode (32-bit
# encodings) while the runtime is Thumb-2 (2026-10-29 census). TF is part of the object-cache key.
if T == "vita" and os.environ.get("SA2V_THUMB") == "1": TF = TF + ["-mthumb"]
off = {}
for line in open(os.path.join(ROOT, f"build/x87sem/offsets_{T}.h")):
    p = line.split()
    if len(p) == 3: off[p[1]] = p[2]
# SA2V_X87_LAYOUT=fx (opt-in, default output unchanged): x87 slots in the FXSAVE order, the double 8-byte aligned at
# 2480 + 16 k (tools/x87sem/x87_layout.py). The runtime must then be built with tools/x87sem/x87fx/offsets_*.h
# (CMake -DSA2V_X87_FX=ON), and EVERY translated object of a binary must use the same layout.
X87_FX = os.environ.get("SA2V_X87_LAYOUT", "") == "fx"
if os.environ.get("SA2V_X87_LAYOUT", "") not in ("", "fx", "remill"): sys.exit("SA2V_X87_LAYOUT must be fx or remill")
SW = next(v for k, v in off.items() if k.endswith("_FPU_SW")); CW = next(v for k, v in off.items() if k.endswith("_FPU_CW"))
X = os.path.join(ROOT, "tools/x87sem")


# --- speed-ups that cannot change the output ------------------------------------------------------------------
re._MAXCACHE = 8192   # the passes build many per-name patterns; the default 512-entry cache thrashes
for _d in ("tools/s8", "tools/s7"):
    sys.path.insert(0, os.path.join(ROOT, "research/OpenSA2", _d))
try:   # f80_double._name_re(name) is a pure function of its argument: remember the compiled pattern across modules
    import functools, f80_double as _F80
    _F80._name_re = functools.lru_cache(maxsize=None)(_F80._name_re)
except Exception:
    pass
CODE = {}   # script path -> compiled code (runpy.run_path recompiled the script for every module)


def run_py(script, argv, stdout_path=None):
    """run a pass script as __main__ in this process (same as `python3 -I script argv...`, as runpy.run_path did,
    but compiling each script once)"""
    old = sys.argv; t0 = time.time()
    sys.argv = [script] + argv
    buf = io.StringIO()
    if script not in CODE: CODE[script] = compile(open(script).read(), script, "exec")
    mod = types.ModuleType("__main__"); mod.__file__ = script; saved = sys.modules.get("__main__")
    sys.modules["__main__"] = mod
    try:
        with contextlib.redirect_stdout(buf):
            exec(CODE[script], mod.__dict__)
    except SystemExit as e:
        if e.code not in (None, 0): raise RuntimeError(f"{os.path.basename(script)} exit {e.code}")
    finally:
        sys.argv = old; sys.modules["__main__"] = saved
        k = os.path.basename(script); TIMES[k] = TIMES.get(k, 0) + time.time() - t0
    if stdout_path: open(stdout_path, "w").write(buf.getvalue())


CL = ["clang"] + TF + ["-O2", "-Wno-override-module"]
# PGO of the translated code (docs/SA2NX_FINDINGS.md, chao-pgo): extra clang arguments for round 1 only, e.g. -fprofile-generate (host
# instrumentation run) or -fprofile-use=FILE.profdata -Wno-profile-instr-missing (the Vita build with the host profile). They are part of
# the round-1 cache key; flags_local and the later rounds see the resulting !prof metadata in the IR.
PGO_R1 = os.environ.get("SA2V_PGO_R1", "").split()
PGO_FINAL = os.environ.get("SA2V_PGO_FINAL", "").split()   # extra args for the last clang -c only (e.g. -mllvm -hot-cold-split=true: outlines cold regions of profiled functions)
# p1-calli (2026-12-10, opt-in, default output and cache keys unchanged): SA2V_CALLI_IC=all | FILE (guest VAs, one hex per line) rewrites the
# indirect calls/jumps of those modules into per-site inline caches (tools/calli/ic_pass.py) after flags_local, i.e. after the PGO round
# (profile matching unchanged). The runtime switch is run.cfg calli_ic=1 (sa2v_glue.c); with calli_ic=0 the sites call the dispatcher as before.
CALLI = os.environ.get("SA2V_CALLI_IC", "")
CALLI_ALL = CALLI == "all"
CALLI_SET = {int(v, 16) for v in open(CALLI).read().split()} if CALLI and not CALLI_ALL else set()


def calli_on(base):
    if CALLI_ALL: return True
    m = re.fullmatch(r"boot_([0-9a-f]+)", base)
    return bool(m) and int(m.group(1), 16) in CALLI_SET


def clang_batch(files, args, outdir):
    """clang ARGS on many inputs; outputs land in outdir named after each input"""
    if not files: return
    t0 = time.time()
    r = subprocess.run(CL + args + [os.path.abspath(f) for f in files], cwd=outdir, capture_output=True, text=True)
    if r.returncode:
        # one bad module fails the whole call: retry one by one so only the bad one is lost
        for f in files:
            subprocess.run(CL + args + [os.path.abspath(f)], cwd=outdir, capture_output=True)
    k = "clang " + " ".join(args); TIMES[k] = TIMES.get(k, 0) + time.time() - t0


# --- content-addressed cache -----------------------------------------------------------------------------------
CACHE = os.environ.get("SA2V_OBJ_CACHE", "build/obj-cache")
CACHE = None if CACHE.lower() in ("off", "0", "no", "") else os.path.join(ROOT, CACHE)


def _h(*parts):
    h = hashlib.sha256()
    for p in parts:
        b = p if isinstance(p, bytes) else str(p).encode()
        h.update(len(b).to_bytes(8, "little")); h.update(b)
    return h.hexdigest()


def _read(rel):
    return open(os.path.join(ROOT, rel), "rb").read()


def _envs(*rels):
    """values of the SA2V_* variables that the given scripts mention (they may change what a script writes)"""
    names = set()
    for r in rels: names |= set(re.findall(rb"SA2V_[A-Z0-9_]+", _read(r)))
    out = []
    for n in sorted(names):
        v = os.environ.get(n.decode())
        out.append((n, v))
        if n == b"SA2V_SPEC_RANGES" and v: out.append(("ranges", open(v, "rb").read()))
        if n == b"SA2V_RET_FLAGS_NEED" and v: out.append(("retneed", open(v, "rb").read()))   # the list, not its path
    return out


COLD_LIST = os.environ.get("SA2V_COLD_LIST")
COLD_MODE = os.environ.get("SA2V_COLD_MODE", "os")
COLD = {int(v, 16) for v in open(COLD_LIST).read().split()} if COLD_LIST else set()
if COLD_LIST and COLD_MODE not in ("os", "drop"): sys.exit(f"SA2V_COLD_MODE must be os or drop, not {COLD_MODE}")


def is_cold(base):
    m = re.fullmatch(r"boot_([0-9a-f]+)", base)
    return bool(m) and int(m.group(1), 16) in COLD


def cold_rewrite(path):
    """size attributes / no fast clone for a cold module (top0_version.py output, in place)"""
    t = open(path).read()
    if COLD_MODE == "drop":   # the wrapper's fast-path condition becomes false: the .top0 clone is dead and deleted
        t = t.replace("  %go = and i1 %is0, %ispc24\n", "  %go = and i1 %is0, false\n").replace("  %go = and i1 %is0, true\n", "  %go = and i1 %is0, false\n")
    else:
        t = re.sub(r"(define internal ptr @sub_[0-9a-f]+\.top0\([^)]*\) noinline)", r"\1 minsize optsize", t)
    if ".generic(" not in t:  # not versioned: the function itself
        t = re.sub(r"^(define ptr @sub_[0-9a-f]+\(ptr noalias %state, i32 %program_counter, ptr noalias %memory\))", r"\1 minsize optsize", t, flags=re.M)
    open(path, "w").write(t)


if CACHE:
    try:
        cb = os.path.realpath(shutil.which("clang")); st = os.stat(cb)
        clang_id = (subprocess.run(["clang", "--version"], capture_output=True, text=True).stdout, cb, st.st_size, st.st_mtime_ns)
        S1F = ["tools/x87sem/preempt.py", "tools/x87sem/prepass.py", "tools/x87sem/f80_double_sa2v.py",
               "research/OpenSA2/tools/s8/f80_double.py", "research/OpenSA2/tools/s7/f80_legalize.py", "tools/vita_ir_cleanup.py"]
        if X87_FX: S1F.append("tools/x87sem/x87_layout.py")   # only then: default keys unchanged
        K_CLEAN = _h("clean", CACHE_SCHEMA, T, sys.version.split()[0], [_read(f) for f in S1F], _envs(*S1F))
        TOP0 = "tools/x87sem/top0_version.py"; FL = "tools/x87sem/flags_local.py"
        K_TOP0 = _h("top0", _read(TOP0), _read(f"build/x87sem/offsets_{T}.h"), SW, CW, T, _envs(TOP0))
        K_R1 = _h("round1", CACHE_SCHEMA, clang_id, TF, PGO_R1, [open(a.split("=", 1)[1], "rb").read() for a in PGO_R1 if a.startswith("-fprofile-use=")])
        K_O2 = _h("o2", CACHE_SCHEMA, clang_id, TF, T, PGO_FINAL)   # clang round 2 + -c
        K_OBJ = _h("object", K_O2, _read(FL), _envs(FL))
        if CALLI: K_OBJ = _h(K_OBJ, "calli", _read("tools/calli/ic_pass.py"), "all" if CALLI_ALL else sorted(CALLI_SET))
        K_CHAIN = _h("chain", K_CLEAN, K_TOP0, K_R1, K_OBJ)
    except Exception as e:
        print("cache disabled:", e); CACHE = None


def _bp(kind, h):
    return os.path.join(CACHE, T, "blob", h + (".o" if kind == "o" else ".ll.gz"))


def _atomic(path, data):
    try:
        os.makedirs(os.path.dirname(path), exist_ok=True)
        fd, tmpn = tempfile.mkstemp(dir=os.path.dirname(path), prefix=".tmp")
        with os.fdopen(fd, "wb") as f: f.write(data)
        os.replace(tmpn, path)   # atomic: a reader sees the whole file or none
    except OSError:
        pass


def memo_get(key):
    try:
        return open(os.path.join(CACHE, T, "memo", key[:2], key), "r").read().strip() or None
    except OSError:
        return None


def memo_put(key, val):
    _atomic(os.path.join(CACHE, T, "memo", key[:2], key), val.encode())


def blob_get(kind, h):
    """bytes of the blob (IR is stored gzip-compressed, returned decompressed), or None"""
    if not h: return None
    try:
        d = open(_bp(kind, h), "rb").read()
        return d if kind == "o" else gzip.decompress(d)
    except (OSError, EOFError, gzip.BadGzipFile):
        return None


def blob_put(kind, data):
    h = hashlib.sha256(data).hexdigest()
    if not os.path.exists(_bp(kind, h)): _atomic(_bp(kind, h), data if kind == "o" else gzip.compress(data, 1))
    return h


def sha(data):
    return hashlib.sha256(data).hexdigest()


os.chdir(ROOT)
tmp = tempfile.mkdtemp(prefix="sa2v_pb_")
try:
    failed = []
    os.makedirs(OUT, exist_ok=True)
    for sub in "abcde": os.makedirs(os.path.join(tmp, sub), exist_ok=True)

    def deliver(base, data):
        fd, tmpn = tempfile.mkstemp(dir=OUT, prefix=".hit"); os.write(fd, data); os.close(fd)
        os.replace(tmpn, os.path.join(OUT, base + ".o"))

    class M: pass
    mods, n_hit = [], 0
    for i, src in enumerate(INS):
        m = M(); m.src, m.n = src, f"m{i}"
        m.base = os.path.basename(src)
        m.base = m.base[:-len(".sa2v.ll")] if m.base.endswith(".sa2v.ll") else m.base
        m.hb = m.chain = None
        if CACHE:
            m.hs = sha(open(src, "rb").read()); m.chain = _h(K_CHAIN, m.hs) if not COLD_LIST else _h(K_CHAIN, m.hs, "cold", COLD_MODE, is_cold(m.base))
            o = blob_get("o", memo_get(m.chain))
            if o is not None: deliver(m.base, o); n_hit += 1; continue
        mods.append(m)
    # clean IR (preempt, prepass, f80_double, cleanup), then top0_version (always runs: milliseconds)
    r1 = []
    for m in mods:
        b = os.path.join(tmp, m.n)
        try:
            cl = blob_get("ll", memo_get(_h(K_CLEAN, m.hs))) if CACHE else None
            if cl is not None: open(b + ".clean.ll", "wb").write(cl)
            else:
                run_py(f"{X}/preempt.py", [m.src, b + ".pre.ll"])
                run_py(f"{X}/prepass.py", [b + ".pre.ll", b + ".pc24.ll"], b + ".pc24.json")
                run_py(f"{X}/f80_double_sa2v.py", ["rewrite", b + ".pc24.ll", b + ".dbl.ll", "--stats", b + ".dbl.json"])
                if X87_FX:   # x87 slot layout "fx" (tools/x87sem/x87_layout.py): the double at 2480 + 16 k, 8-byte aligned
                    run_py(f"{X}/x87_layout.py", [b + ".dbl.ll", b + ".dblx.ll", "--stats", b + ".dblx.json"])
                    os.replace(b + ".dblx.ll", b + ".dbl.ll")
                run_py(os.path.join(ROOT, "tools/vita_ir_cleanup.py"), [b + ".dbl.ll", b + ".clean.ll"])
                if CACHE: memo_put(_h(K_CLEAN, m.hs), blob_put("ll", open(b + ".clean.ll", "rb").read()))
            ap = os.path.join(tmp, "a", m.n + ".ll")
            run_py(f"{X}/top0_version.py", [b + ".clean.ll", ap, SW, CW, T], b + ".top0.json")
            if COLD and is_cold(m.base): cold_rewrite(ap)
            if CACHE:
                m.k_r1 = _h(K_R1, sha(open(ap, "rb").read()))
                m.hb = memo_get(m.k_r1); bl = blob_get("ll", m.hb)
                if bl is not None: open(os.path.join(tmp, "b", m.n + ".ll"), "wb").write(bl); continue
            r1.append(m)
        except Exception as e:
            failed.append((m.src, str(e)))
    # round 1 (-O2 to IR) for the functions whose top0 output is new
    clang_batch([os.path.join(tmp, "a", m.n + ".ll") for m in r1], ["-S", "-emit-llvm"] + PGO_R1, os.path.join(tmp, "b"))
    ok = []
    for m in mods:
        if any(f[0] == m.src for f in failed): continue
        o1 = os.path.join(tmp, "b", m.n + ".ll")
        if not os.path.exists(o1): failed.append((m.n, "clang round 1")); continue
        data = open(o1, "rb").read()
        if CACHE and m in r1: m.hb = blob_put("ll", data); memo_put(m.k_r1, m.hb)
        if CACHE:
            m.k_obj = _h(K_OBJ, sha(data))
            ob = blob_get("o", memo_get(m.k_obj))
            if ob is not None:
                deliver(m.base, ob); memo_put(m.chain, memo_get(m.k_obj)); n_hit += 1; continue
        try:
            cp = os.path.join(tmp, "c", m.n + ".ll")
            run_py(f"{X}/flags_local.py", [o1, cp], os.path.join(tmp, m.n + ".flags.json"))
            if CALLI and calli_on(m.base):   # p1-calli: per-site inline caches (in place)
                run_py(os.path.join(ROOT, "tools/calli/ic_pass.py"), [cp, cp, T])
            if CACHE:   # early cutoff: flags_local changed but wrote the same IR as before for this function
                m.k_o2 = _h(K_O2, sha(open(cp, "rb").read())); h = memo_get(m.k_o2); ob = blob_get("o", h)
                if ob is not None:
                    deliver(m.base, ob); memo_put(m.k_obj, h); memo_put(m.chain, h); n_hit += 1; continue
            ok.append(m)
        except Exception as e:
            failed.append((m.n, str(e)))
    clang_batch([os.path.join(tmp, "c", m.n + ".ll") for m in ok], ["-S", "-emit-llvm"], os.path.join(tmp, "d"))
    clang_batch([os.path.join(tmp, "d", m.n + ".ll") for m in ok if os.path.exists(os.path.join(tmp, "d", m.n + ".ll"))],
                ["-c"] + PGO_FINAL, os.path.join(tmp, "e"))
    for m in ok:
        o = os.path.join(tmp, "e", f"{m.n}.o")
        if os.path.exists(o):
            if CACHE:
                ho = blob_put("o", open(o, "rb").read()); memo_put(m.k_o2, ho); memo_put(m.k_obj, ho); memo_put(m.chain, ho)
            shutil.move(o, os.path.join(OUT, m.base + ".o"))
        else: failed.append((m.src, "no object"))
    for f in failed: print("FAILED", f[0], f[1])
    if os.environ.get("SA2V_PB_TIMES"):
        print("times", {k: round(v, 2) for k, v in TIMES.items()}, "cache_hits", n_hit, "of", len(INS))
finally:
    if os.environ.get("SA2V_KEEP_TMP"): print("kept", tmp)
    else: shutil.rmtree(tmp, ignore_errors=True)
