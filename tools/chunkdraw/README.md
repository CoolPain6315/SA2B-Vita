# chunkdraw: display-pass breakdown and the native GC-model draw (helper, 2026-10-23/24)

All numbers HOST-MEASURED (Mac, `tools/chunkdraw/build.sh` harness = boot_stage 13 City Escape, unpaced, recorder
backend with a discarding sink) unless marked. Nothing here has run on the Vita.

## 1. What the display pass is (VERIFIED)
- D3D9 stream of City Escape (542 gameplay frames, `stream_draws.py` + `rows_stats.py` + `com_calls.py`): draws/frame mean
  721 (p50 923, max 1537): **DrawPrimitive from vertex buffers 651.5/frame** (avg 21 vertices; 94 % layout
  pos+colour+uv stride 24, VS 5507882cdba5 on 87 %), DrawPrimitiveUP only 68/frame. 5,520 COM calls/frame:
  SetVertexShaderConstantF 2,175, SetStreamSource 718, SetPixelShaderConstantF 665, DrawPrimitive 653,
  SetSamplerState 513, SetTexture 472, SetVertexShader/PixelShader 65 each, SetRenderState 50.
- So the dominant path is NOT CPU-transformed chunk strips: it is the **GC ("Ginja") model draw, guest 0x42BED0**
  (model-space vertex buffers, matrices as VS constants = already a GPU transform). Per model: opaque + translucent
  mesh sets; per mesh set 0x42BDB0 (state list diff -> handlers at 0x174B334), 0x41BAD0 (vertex declaration when
  flagged), 0x41C9B0 (display-list cache std::map at 0x1AF10C4 -> 0x41BE30 per cached draw -> device wrapper 0x867FB0
  -> SetStreamSource/SetVertexDeclaration/DrawPrimitive). The Ninja chunk path 0x42D500 (CPU transform, UP strips) is
  70 models/frame.
- Timers (`SA2V_CHUNKDRAW_STATS=1/2`, wall clock, quiet Mac): display pass 0x4704B0 ~2.5 ms/frame; **GC models ~188
  calls, ~850 mesh sets, ~1.5 ms = ~60 % of the display pass**; chunk 0.2 ms (8 %). Inside the GC path: state lists
  0.75-0.86 ms (texture handler 801 calls 0.33 ms, lighting 202 / 0.18, cb10 187 / 0.10, cb9 202 / 0.07, ambient 193 /
  0.056, blend 188 / 0.046), display-list draws 0.56-0.59 (cache lookup ~0.19, 1,050 cached draws 0.36).
- Elimination (`SA2V_CHUNKDRAW_SKIP=1`, image changes): display 2.5 -> 1.1 ms/frame, whole run 5.65 -> 3.84 s (-32 %).
- Sampled categories of the display pass (`prof_tree.py`): translated guest 32 %, x86c natives 40 %, D3D9 front end +
  COM 17 %, glue/dispatch 9.5 %. Vita prof1 (evidence/sa2v-vita-04/prof1): GXM backend per draw ~5 us (draw call 2.2,
  constants 0.8, textures 0.6, vertex copy 0.5, validate 0.4) = ~5-6 ms of the ~53 ms display pass (ESTIMATE from
  sample shares); the rest is guest code per mesh set (~40 us/draw, ESTIMATE).

## 2. Options (estimates are ESTIMATES)
| option | Vita gain per drawn frame | effort | notes |
|---|---|---|---|
| (a) native GC-model draw (this prototype) | ~4-7 ms of ~102 ms (+5-7 % fps) | done on host; Vita A/B left | replaced guest code is ~8 % of Vita main-thread samples (prof1); host GC path -27..-32 % |
| (a+) more native coverage: decl rebuild 0x41BAD0 (233/frame), cache-map lookup memo, chunk 0x42D500 | ~2-4 ms | MEDIUM each | lookup memo needs a hook on the map clear 0x41C150 to stay exact |
| (b) batch consecutive same-state draws | ~0.5-1 ms | MEDIUM | 33 % mergeable by state but every mesh set has its own VB; only the backend's draw call is saved |
| (c) GPU transform | already the case for 90 % of draws | - | only the chunk path (~4 ms Vita, est.) transforms on the CPU; rewrite = HIGH effort for <= 3 ms |
| (d) GXM backend on another core (render thread) | ~5-6 ms | HIGH | GPU is idle; needs command packets + resource lifetime rules |

## 3. Prototype: `runtime/native/sa2v_chunkdraw.c` (run.cfg `chunkdraw=1`, default 0)
Semantic C of 0x42BED0, 0x42BE10, 0x42BDB0 with handlers 0/1/6/7 (memory), 8 texture (0x42BC40 -> 0x42D6D0 -> 0x41FA60
-> wrapper 0x867540/0x868310/0x868280, 0x4243F0), 2 lighting (0x42B7E0/0x42B780, x86c 0x41F620 called), 4 blend
(x86c 0x420480 called), 5 ambient (0x41F4E0 called), 9 (0x42BC70, wrapper 0x866E80/0x866DE0), 10 (0x42BD50 ->
0x41FC30, x86c 0x424480 called), the early-outs of 0x42C030/0x42C0A0/0x42C170/0x41BAD0, and the cache hit of 0x41C9B0
(0x421240 lookup, 0x41BE30, 0x867FB0, 0x85E770, 0x868400). Anything else (callback mode [0x25F02D8] & 80000h, ambient
conversion & 30h, other wrapper methods, cache misses, first draws) runs the guest's own code with the guest's
registers. The frames of 0x42BED0, 0x42BDB0 and the native handlers are written like the guest's (handlers read stack
neighbours as unset constant lanes). Not reproduced (dead): ECX/EDX after 0x42BED0 (its only caller 0x42B5A0 does not
read them), flags, x87 slot contents, deeper stack residue.
- **Exactness (VERIFIED, host):** identical D3D9 call streams (every call, argument and blob) and identical
  render-state memory after every display pass, final build: City Escape 2,000 frames (15.6 M records), stage 22
  1,200 frames, with frame-timed input (`ABSIN=1`); earlier builds: stage 3 1,200, City Escape 2,000 + 300-frame file
  compare. The checker catches one corrupted sampler state (`SA2V_CHUNKDRAW_FAULT`). Harness caveat (VERIFIED by code
  reading): the default input script is relative to the gameplay frame the sampler thread polls (every 2 ms), which can
  shift by one frame between runs; three earlier mode-0-vs-1 runs diverged that way (from frame ~329/508, gameplay
  positions, not draw state) and none with `ABSIN=1`, which the verify scripts now use.
- **Speed (host, min of 3 interleaved, thread-CPU timers):** GC path 1.465 -> 1.069 ms/frame (-27 %; ~-32 % without
  the ~0.2 ms timer cost), display pass 2.72 -> 2.22 ms (-18 %), whole run 6.10 -> 5.37 s (-12 %). 21 % of what
  remains is the host-only recorder; the rest is COM/front end, x86c leaves (0x41F620/0x4241E0, 0x424480), the
  declaration rebuild and the cache-map walk (memory-bound).
- Vita: `arm-vita-eabi-gcc -O2 -Wall -Wextra` clean, 8.3 KB text; NOT run.

## 4. Integration (lead)
1. `poc/sa2v-vita/CMakeLists.txt` RT_SRCS += `native/sa2v_chunkdraw.c`; `runtime/Makefile` NATIVE += the same (host link).
2. `runtime/native/sa2v_native_logic.c`: rename the DEFINITION line `void *sub_42bed0(void *state, uint32_t pc, void *memory) {`
   to `void *cdx_42bed0(...)` (keep the `gfn ... sub_42bed0` declaration: 0x42B5A0's call then reaches the wrapper).
   `tools/x87sem/difftest/logic_native_diff.sh` then needs `-Dcdx_42bed0=sub_42bed0` (or test cdx_42bed0).
3. `poc/sa2v-vita/src/main.c`: run.cfg `chunkdraw=N` -> `sa2v_chunkdraw_mode` (`sa2v_chunkdraw.h`), log it.
4. Vita A/B: boot_stage=13, `chunkdraw=0` vs `1`, same frameskip, prof_from: GPUSTAT/TICK ms per frame; PROF samples of
   0x42BED0 (the native marks sa2v_cur_fn = 0x42BED0). Then host `tools/chunkdraw/verify_long.sh` after any change.

## 5. Tools (host)
`build.sh` (harness, ~10 s), `run_prof.sh OUT.bin FROM TO [BIN]` (env STAGE, SA2V_CHUNKDRAW*), `ab.sh [MODE] [REPS]`,
`verify.sh [FRAMES]` (stream files, ~2x50 MB/100 frames; disk!), `verify_long.sh [FRAMES] [MODE]` (FIFO hashes, no disk, preferred),
`stream_cmp.py`, `stream_diff_at.py`, `stream_hash.py`, `prof_tree.py` / `leaf_under.py` (sample trees), `rows_stats.py`,
`com_calls.py`.

## 6. Round 2 (2026-10-24): chunkdraw is a bitmask
`chunkdraw=1` GC-model draw (above), `+2` native vertex-declaration rebuild, `+4` display-list lookup memo (needs the
0x41C150 hook), `+8` reserved (chunk path, not done). Play setting to test: `chunkdraw=7`.
- **+2 (0x41BAD0):** 41B930 + element build native; the device wrapper's 0x85F9E0 -> 0x85D7E0 vector scan (608h-byte
  records, 0x85D5B0's packed key per element) done in C, its 0xC20-byte frame's copy written like the guest; not found
  -> the guest's 0x85F9E0 (creates the declaration). 234 rebuilds/frame, all found natively after warm-up.
- **+4 (memo):** 1,024-entry direct-mapped memo list -> map node, valid until the next 0x41C150 (the only code that
  removes nodes; VERIFIED from every reference to 0x1AF10C4: lookup 0x41C8A0, inserts 0x4210A0 from 0x41C9B0, clear
  0x41C150, static ctor/dtor), checked against the node's key. 757 of 907 lookups/frame hit.
  Game build: define `SA2V_HAVE_CDX_41C150` and link the translated 0x41C150 renamed (Vita:
  `arm-vita-eabi-objcopy --redefine-sym sub_41c150=cdx_41c150 build/sa2v-vita/obj/sub_41c150.o <dir>/cdx_41c150.o`, as
  tools/vita_fsk_obj.sh does for frameskip; host link_all: the same rename). Without the define the bit is ignored
  and sub_41c150 is not defined (no link change).
- **Exactness (VERIFIED, host, mode 7):** City Escape 2,036 stage frames (15.8 M records) + render-state memory 2,004
  passes; stage 22 1,213 frames; stage 3 1,226 frames; a forced cache clear mid-run (`SA2V_CHUNKDRAW_FORCECLEAR=400`,
  both runs) 1,523 frames identical (exercises the memo epoch: ~850 misses after the clear, then memo hits again);
  `SA2V_CHUNKDRAW_MEMOCHECK=1` (memo vs tree walk at every hit): 0 mismatches in 3,500 frames.
- **Speed (host, min of 3 interleaved, thread-CPU timers):** vs mode 1: GC path 1.170 -> 1.067 ms/frame (-9 %),
  display pass 2.426 -> 2.279 (-6 %), run wall 5.80 -> 5.42 s; mode 3 alone -3 % GC. Vs mode 0 (loaded Mac): GC
  2.918 -> 1.929 (-34 %), display 5.30 -> 4.06 ms. The declaration rebuild went 0.38 -> 0.06 ms (stats=2, inflated
  timers); both pieces are memory-bound scans/walks, so the Vita gain may be relatively larger (UNVERIFIED).
- **Chunk path (+8) not done, by measurement:** the Ninja object tree 0x782420 is 3.8 top-level calls, 0.6-0.68 ms =
  17-19 % of the display pass (loaded Mac), of which the chunk models 0x42D500 (70/frame) are ~0.32 ms, already mostly
  x86c/semantic natives (vertex loops 0x42ED60/0x42ECD0, strips 0x42E1E0, polygon interpreter 0x42CAD0); estimated gain
  of a full native <= 0.1 ms host (~3 % of the pass): not justified yet. The tree walk itself (0x781A20 per-node
  matrices, callbacks) is the other half; profile it on the Vita first.
- **Verification notes:** stream frames are compared from the first stage frame with the loading-screen offset
  searched (loading frames vary by host timing); runs go in parallel (verify_long 311 -> 172 s for 2,000 frames);
  `SERIAL=1` runs them one after the other; `WDIR` gives each run its own work directory.

## 7. Round 3 (2026-10-24): what is left inside 0x42BED0, and +16 direct COM
- Host profile of mode 7 (leaves under 0x42BED0, recorder excluded): the native's own code 24 % (memory-latency bound:
  the cache-map memo/walk, the texture chain [[[0x2670544]+20h]]..., the mesh-set lists), COM dispatch ~23 %
  (sa2v_com_call_rt 9.9, thunk 4.0, dispatch 3.1, fast_obj 2.1, com_lookup 2.0, glue_lookup 1.0), D3D9 methods ~8 %,
  x86c leaves (0x41F620/0x4241E0/0x424480/0x420480) ~3 %.
- **+16 (CDW_DCOM):** the native calls the runtime's COM method table directly (`com_direct` in sa2v_chunkdraw.c, no
  runtime/com change): own-core mode = sa2v_com_call_unlocked's conditions and behaviour (unlocked-eligible methods
  only; others dispatch as before); otherwise sa2v_com_call_rt's fast path incl. counters and the `after` hook (the
  host recorder). The guest stack still gets return address/this/arguments. Host: own-core path UNTESTED (the host
  harness has no own-core mode); non-own-core path verified.
- **Memo:** 1,024 sets x 2 ways of (key, node), 16 KB, emptied on a new map epoch: hits 757 -> 887-900 of 907/frame.
- **Exactness (VERIFIED, host, mode 23 vs 0, `verify_long.sh`):** City Escape 594 + 695 stage frames (the latter with a
  forced cache clear at pass 300), stage 22 594 frames: D3D9 streams and render-state memory identical.
- **Speed (host, min of 3):** mode 7 -> 23: GC path 1.043 -> 0.968 ms/frame (-7 %), display 2.221 -> 2.139. Mode 0 -> 23:
  GC path 1.459 -> 0.976 (-33 %), display 2.669 -> 2.161 (-19 %), run wall 5.75 -> 5.08 s. (27 % of what remains under
  0x42BED0 on the host is the host-only recorder.)
- Note: the host harness does not call sa2v_rt_set_current; the research build falls back to prof_glue's g_rtp.

## 8. Round 4 (2026-10-24): +32 prefetch (CDW_PREF)
At the start of each mesh set the native issues memory hints for the next one: its state-list entries, the memo'd
display-list node (+0x24 list head) and the texture-table entry of its state-8 word. Hints only (`__builtin_prefetch`
= ARM `pld`): no memory or result changes. Host (Intel, strong hardware prefetch/out-of-order): neutral, mode 23 vs 55
GC path 0.948 vs 0.950 ms/frame (min of 4); D3D9 stream + render state identical (600 frames). The bet is the Vita's
Cortex-A9, which overlaps far fewer misses on its own: Vita A/B `chunkdraw=23` vs `55` decides (UNVERIFIED).
Remaining cost under 0x42BED0 on the host is spread thin (no line above ~6 %): COM marshalling/checks, the device-wrapper
cache compares, the memo/node reads, the texture chain.

## 9. Sonic's cost (2026-10-24)
- Host, per top-level Ninja object tree 0x782420 (stats line "object trees"): two trees of 34 chunk models each are
  drawn every frame in City Escape gameplay (the player model in the main pass and, HYPOTHESIS, in the shadow-map pass),
  0.13-0.16 + 0.22-0.25 ms/frame (chunk models 0x42D500 0.055 + 0.14 ms of it); everything else in the trees ~0.03 ms.
  Together ~0.37 ms of a ~2.2 ms display pass (~17 %); skipping all trees (bit 64, test only) drops the pass by
  ~0.4-0.7 ms (noisy: the run differs once the image differs).
- Vita prof4 GPUSTAT: wall 65-68 ms/frame at 15 fps, GPU busy 63-65 ms ("upper"), 35.5 ms of it after Present: the
  frame is GPU-bound now, so a CPU-side Sonic speed-up cannot raise fps much; fps depending on Sonic's distance to the
  camera fits pixel cost (fill / pixel-shader work), not his vertex count (HYPOTHESIS).
- NEON skinning cannot be bit-exact in general: Advanced SIMD on the A9 always flushes denormals to zero and uses the
  default NaN, the x87/VFP path does not. Exact only where no denormal/NaN occurs (not provable for game data).
- Bit 64 (CDW_SKIPTREE, test only): sub_782420 returns at once at the top level. Game build: define
  SA2V_HAVE_CDX_782420 and link the translated 0x782420 renamed cdx_782420 (objcopy, as for 0x41C150).

## 10. Round 5 (2026-10-27, fps helper): per-stage cost of the native's COM calls, and +128 direct front-end calls
Host, `SA2V_CHUNKDRAW_STAGES=1|2` (rdtsc around every COM call the native issues: dispatch = com() + com_direct's checks,
front end = the method, backend = the backend call, recorder hook = the host-only `after` observer; `=2` puts the GXM
submission thread with a null inner backend under the front end so the record's producer cost is measured as on the
Vita). Mode 23, City Escape gameplay frames 605-1205, quiet Mac (-O1 harness; HOST-MEASURED, ns per call):
| method (calls/frame) | total | dispatch | front end | backend record (STAGES=2) | recorder hook (host only) |
|---|---|---|---|---|---|
| SetVertexShaderConstantF (330-365) | 127-157 | 39-48 | 23-29 | 0 | 65-81 |
| SetPixelShaderConstantF (170-190) | 124-153 | 37-46 | 19-24 | 0 | 67-83 |
| SetStreamSource (1015-1075) | 179-220 | 97-119 | 33-41 | 0 | 49-60 |
| DrawPrimitive (1020-1080) | 116-143 | 35-43 | 28-34 | 8 (null) / 83-91 (thread record) | 45-56 |
| SetTexture (678-724) | 152-189 | 72-88 | 36-46 | 0 | 43-55 |
| SetSamplerState (796-850) | 92-112 | 36-44 | 11-13 | 0 | 45-55 |
- Totals per frame: COM calls 7,800-8,100 of which 4,000-4,300 by the native (0.54-0.71 ms incl. ~0.2 ms recorder hook)
  and ~1,500 by its x86c leaves (0x424480 cb10 2-3 each, 0x420480 blend 3 wrapper SetState each, 0x41F620 lighting ->
  0x4241E0) through the full dispatcher; the native's guest callees 870-960/frame, 0.29-0.38 ms (330-400 ns each); the
  native's own loops: the remainder of the GC path's 0.86 ms, i.e. < 0.1 ms. Front-end register sets 11,800-12,300/frame,
  60 % unchanged (the front end's compare drops them; no dirty bit). Mode 7 (icall route, `__remill_function_call` ->
  glue -> sa2v_com_call_rt): the same calls cost 107-171 ns each, i.e. the thunk route is ~50-70 ns dearer than
  com_direct on the host; on the Vita (own-core mode: the glue's inlined unlocked path) the 2026-10-26 A/B of 23 vs 7
  found no measurable difference, so dispatch-only savings do not transfer 1:1.
- Scaled to the Vita by the sampler's shares (0x42BED0 ~8 % + COM thunks ~7.3 % of 49.7 ms): the whole per-draw pipeline
  (native + COM + front end + record + x86c leaves) is ~7-8 ms/frame (ESTIMATE), ~0.9-1.4 us per COM call, no stage
  above ~1/3 of it: the lever is fewer dispatches and fewer translated/x86c call chains per mesh set, not one stage.
- **+128 (CDW_DIRECT):** (1) `com_fast`: the native's COM calls go to the front-end method through a per-vtable-slot
  cache of the resolved (device object, method) pair (validated per call: object live + tag, vtable entry unchanged,
  no trap/trace/glue clock; own-core mode: unlocked-eligible slots only, no `after` hook; else sa2v_com_call_rt's
  counters and the recorder's `after` hook), no guest-stack frame (dead below ESP: the method reads `a`); (2) native
  0x420480 (blend) with the wrapper's SetState 0x869070 (cache [dev+300h], force bytes [dev+35Ch], state 7 -> value != 0,
  8/9 -> table [0x174C1D0]; disassembled 2026-10-27) and (3) native 0x424480 (cb10: 0x424FB0 transpose with fld/fstp
  NaN quieting, the two 4-register uploads, the slot-0 float with the frame's lanes), both issuing direct calls. Per
  frame the native now issues ~4,520 direct calls (+374 from cb10, +blend on change) and 543 guest callees (was 872).
- **Exactness (VERIFIED, host, mode 135 vs 0, `verify_long.sh 600 135`):** 607 stage frames / 3,104,825 records
  identical, render-state memory r2-r9 identical over 576 display passes; frame 600 software render (render_frame.py)
  of mode 7 vs 135 recordings byte-identical PNG (evidence/chunkdraw-direct-20261027/, local only: game-derived images stay out of git). `make -C runtime test` 0 failed;
  ARM compile of sa2v_chunkdraw.c OK (11.5 KB text).
- **Speed (host, ab.sh 7 vs 135, min of 3 interleaved at load average 6-8, thread-CPU timers):** GC path 1.062 -> 0.885
  ms/frame (-17 %), display pass 2.287 -> 2.093 (-8 %), run wall 5.06 -> 4.82 s; stage split in mode 135: dispatch 25-27
  ns for constants / draws / sampler states (was 35-48), SetStreamSource 97 and SetTexture 60 (object-touch misses),
  native COM 0.53 ms for 4,520 calls, guest callees 0.22 ms (was 0.29-0.38). Vita: run.cfg `chunkdraw=135` vs `7`
  (UNVERIFIED; ESTIMATE +2-4 % fps, possibly inside the A/B noise as bit 16 was).

## 11. Round 6 (2026-10-27, merge helper): what the cached draws are, +256 one draw per node, +512 unchanged constants not sent
Host census (`SA2V_CHUNKDRAW_MERGE_CENSUS=1` with STATS=1, mode 135, City Escape gameplay frames 305-1205, per frame):
- The native's cache-hit draws: 1,020-1,144/frame (20.6 vertices each) from 805-907 display-list nodes (= mesh sets) of
  171-195 models. A node has ONE element (589-671/frame) or TWO (216-236/frame), never more, and the second element is
  always the OTHER primitive type: fmt 3 TRIANGLELIST (748-843 draws) + fmt 4 TRIANGLESTRIP (272-301): a GX display list
  converts to one list and one strip. So concatenating same-primitive strips merges NOTHING: no node has two of a kind.
- Across nodes of one model with no state call and no guest call between the draws (the only exact cross-node merge):
  18-20/frame (2 %); 33-35 once the unchanged constant uploads are gone (+512). Across models: 0. The rest of the mesh
  sets change texture (SetTexture 678-772/frame, SetSamplerState 796-898/frame, both 0 % redundant at the front end:
  the wrapper caches already drop the equal ones) — merging them needs atlases or per-vertex texture selection, not exact.
- Front-end redundancy of the native's calls (calls / calls whose every register was already the front end's value):
  SetVertexShaderConstantF 646-750 / 598-698 (93 %), SetPixelShaderConstantF 329-382 / 293-340 (88 %) — the cb10
  matrix (0x424480: VS + PS copies + the slot-0 float), cb9 and lighting uploads re-send the same matrix per mesh set;
  SetStreamSource 1,015-1,138 / 0, SetTexture 0, SetSamplerState 0, SetVertexDeclaration 28-31 / 0. The front end drops
  the equal registers, but each call still pays dispatch + method entry (Vita own-core mode: the locked dispatcher,
  these methods are not unlocked-eligible).
- **+256 (CDW_MERGE):** a two-element node (list + strip, same stride, same declaration) is drawn as ONE TRIANGLELIST
  from one vertex buffer built once per node: the list's vertices, then the strip's triangles as list triangles (even t:
  t,t+1,t+2; odd t: t+1,t,t+2 = the strip's facing; a triangle with two byte-identical vertices = zero area, dropped), in
  the node's element order = the same triangles in the same order (z order inside the node unchanged; blend state is the
  mesh set's, applied before the node as before). Nothing is merged across nodes or models. Built through the guest's own
  COM path (CreateVertexBuffer with the first buffer's usage/FVF/pool, Lock, Unlock; the vertices come from the elements'
  buffer stores), kept by node address (2,048-entry table, 88 KB bss) until the next 0x41C150 cache clear, where the
  buffers are released (needs the clear hook of bit 4, else the bit is ignored). Each hit re-checks the two elements,
  their buffers and declarations. Opaque mesh sets only; **+1024 (CDW_MERGE_XLU)** adds the translucent list (same
  guarantees; separate so an A/B can tell them apart). Host: merged draws 219-224/frame opaque (+10-12 translucent with
  1024), 0 refused; buffers built 163 nodes = 250 KB after 1,200 frames (169 / 277 KB with 1024). Per frame: DrawPrimitive
  1,080 -> 861 (-219, -20 %), SetStreamSource 1,073 -> 853; vertices drawn by this path 22.2k -> 25.8k (+16 %: the
  strips' shared vertices are repeated; an indexed-draw variant would avoid that at the price of the GXM indexed path).
- **+512 (CDW_CSKIP):** the native's constant uploads (0x866E80 / 0x866DE0 helpers: cb10, cb9, lighting c155) compare
  the source (n registers, bitwise, as the front end does) with `sa2v_d3d9_of(rt)->st.vsf/psf` first and are not issued
  when equal (not while tracing/trapped; source inside the guest window). Host: 890-1,037 uploads/frame skipped;
  SetVSConstantF 715 -> 53/frame, SetPSConstantF 364 -> 43.
- Per model (188/frame): -1.2 draws, -1.2 SetStreamSource, -5.2 constant uploads; the native's COM calls 4,520 -> ~3,100/frame.
- **Exactness (VERIFIED, host):** software render (tools/census/render_frame.py) of frames 300 and 600 of a City Escape
  recording, mode 135 vs 903 (135+256+512, translucent merged too in that build): PNGs byte-identical (frame 300: 305 ->
  246 draws, 5,350 -> 4,276 triangles; frame 600: 1,190 -> 959 draws, 18,884 -> 15,836 triangles, same pixels shaded).
  Frame 600 of the opaque-only build (903 with 1024 off): see the PERFORMANCE.md entry. verify_long 600 mode 903: the D3D9
  stream differs by design (fewer calls, extra buffer creates), so it is not the test; the render-state memory ranges per
  range (scratch memcmp over the .mem files): mode 647 (skip only) r2-r9 identical over 561 passes; 391/903 (merge) r2, r3,
  r5-r9 identical, r4 differs in heap-pointer dwords only (the game's later allocations move by the merged buffers' heap
  use; `SA2V_CHUNKDRAW_MEMDUMP=P` prints r4 at pass P to see which). r6 (device wrapper) is identical at pass end: the
  stream-source cache [dev+64h] holds the merged buffer after a merged draw, as the device does, and later draws reset it.
- Host speed (ab.sh vs 135, min of 3/2/2): 903 GC path 0.843 -> 0.752 ms/frame (-11 %), display 1.986 -> 1.888 (-5 %);
  647 (skip only) GC -9 %; 391 (merge only) GC -6 %. Vita ESTIMATE ~1.5-2 ms/frame (PERFORMANCE.md). `make -C runtime test` 18,469 checks 0
  failed; ARM compile OK (14.2 KB text, 109 KB bss: memo 16 KB + merge table 88 KB + slot cache).
- Vita: run.cfg `chunkdraw=903` (135 + 256 + 512); `+1024` for translucent nodes. Both bits need bit 1 and bit 4's hook.

## 12. Round 7 (2026-10-27, prof helper): run.cfg `chunkdraw_prof=N`, the per-mesh-set phase profiler that runs on the Vita
Why: the Vita's land-table display costs 15.4 us per draw (PERFORMANCE.md "20:40 On-device CPUDISP") and the host stage
timers of section 10 cannot say where that goes on the device (the 2026-10-27 A/B of bit 512 removed ~1,000 COM calls per
frame and saved nothing measurable, so "dispatch ~1 us" was wrong). This profiler measures the native GC draw's phases
on the Vita itself (and on the host with the same code).
- **Switch:** run.cfg `chunkdraw_prof=N` (poc/sa2v-vita/src/main.c; host research harness: env `SA2V_CHUNKDRAW_PROF=N`).
  0 = off: every timing point is one `if (pf_cur)` on a static that stays 0 (no timer reads, no counters; the per-set
  branch `if (sa2v_chunkdraw_prof)` likewise). N >= 1 = time 1 in N mesh sets (xorshift choice, no aliasing with the
  mesh-set pattern); the other sets pay one increment and one frame-counter compare. `chunkdraw_prof=1` times every set.
- **Phases (exclusive, per sampled mesh set, `pf_*` in runtime/native/sa2v_chunkdraw.c):** `lookup/memo` (cdw_41c9b0_hit
  from entry to the end of the element check: memo probe or map walk; a miss ends it too), each COM call class the
  native issues, timed around the call from the native's side whatever the route (bit 128 direct, bit 16 com_direct, or
  the dispatcher): `SetTexture` (+104h), `SetSamplerState` (+114h), `SetRenderState` (+E4h), `Set*ShaderConstF`
  (+178h/+1B4h), `SetStream/VtxDecl` (+190h/+15Ch), `DrawPrimitive` (+144h; on the Vita this includes the front end's
  record into the GXM submission ring and any wait for ring space), `COM other` (CreateVertexBuffer/Lock/Unlock/Release
  of a changed merged node); `guest callees` = every dcall/icall the native still makes (translated or x86c leaves:
  0x41F620 lighting, 0x42BA60 ambient when [0x25F02D8] & 30h, 0x42B7E0 lights when & 80000h, 0x41C9B0 on a cache miss,
  0x41BAD0, 0x41B1F0, the mode calls 0x42C030/0A0/170, handlers through vcall), inclusive of their own COM calls, also
  listed per target address (16-entry table); `merge build (256)` inclusive of its COM calls; `own bookkeeping` = the
  set total minus all of the above (the state-list diff, texture chain, wrapper caches, memo put, merge-table lookup).
- **Timer:** Vita `sa2v_plat_mono_us()` = sceKernelGetProcessTimeWide (a syscall, 1 us resolution: sums over thousands
  of calls are unbiased, single values are not; the Vita offers no user-mode cycle counter without a kernel module, so
  sampling is the way to keep the cost down); host `clock_gettime_nsec_np(CLOCK_UPTIME_RAW)`. The timer's own cost per
  read is measured at the first mesh set (256 back-to-back reads) and subtracted: 1 read per timed leaf, 2 per leaf + 1
  per set from the set total (reads per sampled set = 2 + 2 x leaves, ~13.4 here). Counts are from the sampled sets,
  scaled by sets/sampled; frames = distinct guest frame-counter values with a GC mesh set (= drawn frames).
- **Report:** `CHUNKDRAW PROF` lines at exit through main.c's `lg` (ux0:data/sa2v/log.txt), after the CPUDISP lines;
  with `prof_from=N` the counts restart at the reset (the header says "since the prof_from reset"), else the whole run.
  Host: the same block per 300-frame window after each `CHUNKDRAW frames` line (STATS=1) and at exit. Format:
  ```
  CHUNKDRAW PROF chunkdraw=903 prof 1/1: frames 300 (guest frames 606-905 with GC mesh sets), models 188.0/frame, mesh sets 851.9/frame (sampled 255580 = 100.0 %), timer 0.04 us/read (13.4 reads per sampled set, subtracted): raw 1.725 ms/frame, corrected 1.291 ms/frame = 1.52 us/set
  CHUNKDRAW PROF phase (exclusive)   ms/frame      %  calls/frame  us/call
  CHUNKDRAW PROF lookup/memo            0.107    8.3        851.3     0.13
  CHUNKDRAW PROF own bookkeeping        0.337   26.1        851.9     0.40
  CHUNKDRAW PROF SetTexture             0.101    7.8        723.8     0.14
  CHUNKDRAW PROF SetSamplerState        0.077    5.9        850.3     0.09
  CHUNKDRAW PROF SetRenderState         0.002    0.1         10.8     0.15
  CHUNKDRAW PROF Set*ShaderConstF       0.015    1.2         95.8     0.16
  CHUNKDRAW PROF SetStream/VtxDecl      0.149   11.5        883.2     0.17
  CHUNKDRAW PROF DrawPrimitive          0.095    7.4        860.9     0.11
  CHUNKDRAW PROF guest callees          0.408   31.6        596.2     0.68
  CHUNKDRAW PROF merge build (256)      0.001    0.1          0.1     7.72
  CHUNKDRAW PROF   guest 0x41f620        0.224   17.3        351.7     0.64
  CHUNKDRAW PROF   guest 0x42ba60        0.081    6.3        192.6     0.42
  CHUNKDRAW PROF   guest 0x42b7e0        0.051    4.0         12.8     4.01
  CHUNKDRAW PROF   guest 0x41c9b0        0.021    1.6          1.1    18.76
  ```
  (HOST-MEASURED, mode 903, City Escape gameplay frames 605-905, loaded Mac; the `%` column is of the corrected total.)
- **Sum check (host):** the raw set total vs the STATS=1 `gc-model 42BED0` time of the same windows: 1.850 / 1.725 / 1.581
  vs 1.933 / 1.802 / 1.649 ms/frame (96 %: the rest is 0x42BED0's per-model prologue, the loop and the stats timer's own
  reads). On the host the timer costs ~25 % of the raw time (13.4 reads x 40 ns per 1.5 us set); on the Vita the syscall
  is dearer (ESTIMATE 0.3-1 us per read, measured and printed in the header line), so use `chunkdraw_prof=8` there:
  ~108 sampled sets per frame, ESTIMATE 1-2 ms/frame of profiler cost, all subtracted from the phases.
- What the host says (mode 903): the native's own work (lookup + bookkeeping) 35 %, the six COM classes ~34 % (0.09-0.17
  us each: dispatch + front end), the guest callees it still runs 31 % (0x41F620 lighting 17 %, 0x42BA60 ambient 6 %,
  0x42B7E0 4 %: x86c/translated leaves whose COM calls go through the full dispatcher). Vita: UNVERIFIED until the lead
  runs it; the point of the tool is that the Vita's split can differ from this one.
- **Exactness (VERIFIED, host):** `verify_long.sh 600 135` with the key off (617 stage frames, 3,187,191 records, 585
  display passes) and with `SA2V_CHUNKDRAW_PROF=1` (613 frames, 3,154,183 records, 581 passes): D3D9 streams and
  render-state memory r2-r9 identical to mode 0 both times. `make -C runtime test` 18,467 checks 0 failed; ARM compile
  (the game build's -O3 -Wall -Wextra flags) clean. Sampling check: mode 135 at 1/8 (12.5 % of 852-908 sets/frame
  sampled) gives the same per-call costs as 1/1 (SetTexture 0.14-0.15 us, own bookkeeping 0.34-0.42 us).
- **Vita use:** run.cfg `chunkdraw=903` (or the play setting) + `chunkdraw_prof=8` + `prof_from=30`; read the `CHUNKDRAW
  PROF` block at the end of log.txt. Expectation to test: the per-draw ~15 us = own bookkeeping + lookup (memory-bound
  on the A9) vs COM classes (the locked dispatcher + front end + GXM record) vs guest callees; whichever is largest is
  the next lever (fewer dispatches, a native 0x41F620/0x42BA60, or a leaner front end).

## 13. Round 8 (2026-10-27, prof helper): the Vita breakdown, the split of "own bookkeeping", native 0x41F620
- **Vita (VERIFIED by the lead, evidence/cdwprof-391, City Escape 110 s, `chunkdraw=391 chunkdraw_prof=8 prof_from=30`):**
  corrected 12.73 ms/frame = 16.6 us per mesh set (766 sets, 180 models per frame; timer 0.69 us/read, 15.7 reads per
  sampled set, raw 20.55 ms): own bookkeeping 4.31 ms (34 %, 5.6 us/set), guest callees 2.72 (0x41F620 0.96 = 307 calls x
  3.1 us, 0x42BA60 0.79 = 176 x 4.5 us, 0x41C9B0 0.37, 0x42B7E0 0.34), DrawPrimitive 1.88 (775 x 2.4 us), lookup 1.06
  (1.38 us per hit), SetStream/VtxDecl 1.00 (1.27 us), SetTexture 0.71 (1.07 us), constants 0.66 (0.72 us),
  SetSamplerState 0.36 (0.47 us). So the native's own work is 5.4 ms, the COM classes 4.6 ms, the guest leaves 2.7 ms.
- **Own-bookkeeping split (same key, extra `CHUNKDRAW PROF   own:` lines):** each sampled set times ONE region in
  rotation (7 regions), so the reads per sampled set grow by 2 only; a region's exclusive time = its inclusive time
  minus the leaves timed inside it (every phase of section 12 is a leaf, their running totals are snapshotted) minus
  the timer cost of those reads. Regions: `state list 42BDB0 (all)` (cdw_42bdb0 minus its handlers' COM/guest calls),
  inside it ` st8 texture chain+caches` (cdw_texture: the texture chain [[[[0x2670544]+20h]]+12*idx+8] -> tex -> tx,
  0x41FA60's table lookups, the wrapper's texture/sampler caches, 0x4243F0), ` st10 cb10 transpose`, ` st4 blend
  caches`, ` st2/9/5 light/cb9/amb` (the native parts of the lighting, cb9 and ambient handlers); `decl rebuild 41BAD0`
  (the native element build + declaration-vector scan); `draw replay+merge tbl` (cdw_41c9b0_hit after the lookup: the
  element loop, the vertex-buffer record reads, the wrapper's stream/declaration caches, the merge-table probe); derived
  lines ` state-list walk only` (= all minus the four handler regions), `model prologue 42BE10` (1 in N models, its own
  2 reads) and `loop/mode/remainder` (= own minus the rest: the loop, the mode early-outs, the sampling itself; the
  timer-perturbation error lands here). Host, mode 903, frames 606-905 (loaded Mac): own 0.435 ms/frame = state list
  0.253 (58 %: st8 texture 0.140 = 32 %, st2/9/5 0.044, cb10 0.031, blend 0.010, walk only 0.027), draw replay 0.093
  (21 %), decl 0.035 (8 %), prologue 0.016 (4 %), remainder 0.038 (9 %). Vita: UNVERIFIED (next run).
  Reading of the Vita's 5.6 us/set with the host shares and the A9's ~0.3-0.6 us per dependent miss (HYPOTHESIS): the
  st8 texture handler's chain is 3 cold dependent lines (the 12-byte texture entry, the texture object, its D3D wrapper)
  plus the sampler/texture cache lines of the device wrapper; the draw replay touches the node (hot after the lookup),
  each element (1 line), its vertex-buffer record (1 line), its attribute block `a1` (1 line) = ~3 cold lines per
  element; the decl rebuild scans 0x608-byte records (one line each per candidate). The Vita split will say which.
- **Native 0x41F620 (bit 128, cdw_41f620/cdw_4241e0):** the per-light constant leaf the native lighting handler called
  307 times per frame on the Vita (3.1 us each): disassembled, it is float copies only (1.0, [0x8AF004], [0x165DFD4], the
  four floats a4 points to) into its frame and the render-state struct, then 2 one-register SetVertexShaderConstantF
  uploads per light slot through the wrapper's +F8h (0x866E80), 7 more when [0x165DFD4] < a1 (an ordered compare; a
  transient in City Escape: pass 260-450 of the verify run), called once per slot 0-3 or twice (slots 0+2 for eax 4,
  1+3 for eax 5). The native issues the same uploads through cdw_866e80 (direct route; with bit 512 the unchanged
  ones are not issued). Pitfall found by the verify: the guest's `fxch` pairs are asymmetric: the a5 selection leaves
  the x87 pair swapped and the `cl & 1` selection swaps it back, so two of the eleven frame values take the opposite
  constant (rs+298h / rs+2A8h differed at pass 260 in the rs dump: `SA2V_CHUNKDRAW_MEMDUMP=260 SA2V_CHUNKDRAW_MEMDUMP_R=7`,
  new: the dump takes a range). Lesson: trace the x87 stack through every fxch, or let tools/x87sem/x86c generate the
  body (it tracks the depth and order); a hand translation of fld/fst selections is where it goes wrong.
  Not covered: the 16 calls per frame of 0x41F620 made by the guest's own 0x42B7E0 (the lights handler when
  [0x25F02D8] & 80000h) — that needs the translated 0x41F620 renamed at link time (as cdx_41c150), a lead-side step.
  Research switch `SA2V_CHUNKDRAW_NOLIGHT=1` runs the guest's 0x41F620 instead (host A/B).
- **0x42BA60 (ambient, 176 calls x 4.5 us on the Vita) not done:** its body is already x86c (sa2v_native_logic2.c); its
  cost is three dispatches into the translated 0x42DA00 (clamp + x255 with a truncating fistp), 0x42DB70 (bytes /
  255.0) and 0x41F4E0 (0x41AE60 bytes/255.0 + one 4-register upload through +F4h), i.e. real x87 arithmetic at PC24/PC53
  (fmul/fdiv by the double 255.0) that needs the x86c generator and its difftest, not a hand translation (see the pitfall
  above). ESTIMATE 0.4-0.6 ms/frame on the Vita when done through the direct route.
- **lookup/memo 1.38 us per hit on the Vita (HYPOTHESIS):** a hit reads the memo line (16 KB table, usually L1-resident),
  then the map node (key at +0Ch, the nil byte at +31h, the list head at +24h, the proxy at +10h: one cold line), the
  list proxy and its target (+14h: two dependent cold lines, "never fail"), and each element's vertex-buffer pointer
  (+8+18h: one cold line per element, 1.3 elements per node) = 4-5 dependent cold lines at 0.3 us each. A per-node side
  table filled at the first hit of an epoch (elements' vbp/fmt/stride/count/decl + the texture chain's result) would
  absorb the proxy and element reads of the lookup and the element/vb/a1 reads of the draw replay (ESTIMATE 1-1.5 us of
  the 1.38 + 1-2 us of the replay per set), if the node's elements and vertex-buffer records never change after the
  node's first replay: the merge bit did not assume that (it re-checks every hit); it must be shown from 0x41C9B0's miss
  path and 0x41BE30 before the table can skip the re-check. Not built in this round.
- **Exactness (VERIFIED, host, fixed build):** `verify_long.sh 600 135` with fresh work dirs: 603 stage frames / 3,072,093
  records and 571 display passes identical (73.6 s); again with `SA2V_CHUNKDRAW_PROF=1`: 601 frames / 3,055,784 records /
  569 passes identical (58.4 s). Harness caveat learned: a work dir reused by a non-ABSIN prof run can leave state that
  makes the next ABSIN run diverge from frame 0 (r2/r4/r5 differ at pass 1): give verify runs fresh `build/chunkdraw/w*`
  dirs; a mode 0 vs 0 `verify_long.sh 300 0` is the determinism control (passed, 32.7 s). `make -C runtime test` 18,467
  checks 0 failed; ARM compile -O3 -Wall -Wextra clean (45.7 KB text).
- **Host speed (min of 2 alternating runs, thread-CPU, `SA2V_CHUNKDRAW_NOLIGHT=1` vs native, mode 135, STATS=1):** GC path
  0.943 -> 0.927 ms/frame (frames 605-905) and 0.872 -> 0.854 (905-1205): -2 % on the host, where the dispatcher is
  cheap; the Vita's 3.1 us per call is dispatch (ESTIMATE -0.4..-0.6 ms/frame there, more with bit 512). Profiler view
  (mode 135, prof=1, frames 606-905): `guest 0x41f620` 0.153-0.175 ms gone, `Set*ShaderConstF` 1,069 -> 1,793 calls/frame
  (its uploads now counted as the native's), guest callees 596 -> 245 calls/frame.

## 14. Round 9 (2026-10-27, prof helper): the ambient handler fully native (0x42BA60 + 0x42DA00 / 0x42DB70 / 0x41F4E0 / 0x41AE60)
- What the Vita paid (evidence/cdwprof-391): `guest 0x42ba60` 176 calls x 4.5 us = 0.79 ms/frame. What that call is: the
  guest's state-5 handler 0x42BA60 (its body is already x86c in sa2v_native_logic2.c) calling 0x42DA00 and 0x42DB70
  (x86c natives too: sa2v_native_ninja2.c / sa2v_native_math.c, reached through the x86c CALL macro = a full register +
  x87 store/reload each) and the translated 0x41F4E0, which dispatches to 0x41AE60 (native) and to the COM upload through
  the full dispatcher. So the lead's "three translated callees" were two x86c natives and one translated function; the
  cost is three CALL round trips + two dispatches + one locked COM call, not the arithmetic.
- **Now (bit 128):** cdw_ambient runs the whole path in C: the colour bytes, then by the byte [0x25F02D8]: bit 10h =
  clamp/pack the four floats at 0x25EFFD0 (0x42DA00); bit 20h = unpack the colour bytes to floats (0x42DB70), add the
  floats at 0x25EFFD0 (x87 sums, PC24-rounded), clamp/pack; else the dword; then 0x41F4E0: 0x41AE60's dword -> four
  floats into the render-state struct +308h and ONE 4-register SetVertexShaderConstantF (c66) through cdw_866de0 (direct
  route, bit 512's skip applies). Falls back to the guest's 0x42BA60 when the wrapper's +F4h is not 0x866DE0, and to the
  round-7 path (native only without bits 10h/20h, guest 0x41F4E0) without bit 128 or with `SA2V_CHUNKDRAW_NOAMB=1`.
- **The leaves and their difftest:** `runtime/native/sa2v_chunkdraw_amb.h` holds the three colour leaves as pure
  functions on guest memory (cdwa_pack = 0x42DA00: clamp to [0,1] with NaN kept, x the double 255.0 at 0x905028 rounded
  to 24 bits under PC24, truncating fistp, bytes [3],[0],[1],[2]; cdwa_unpack_bytes = 0x42DB70 and cdwa_unpack_dword =
  0x41AE60: byte / 255.0 rounded the same way). Their math is the x86c generator's (tools/x87sem/x86c/x86c.py run on the
  objdump listings: build/x87sem/x86c/amb/*.c, same R()/fist_trunc as the existing natives). `tools/chunkdraw/amb_diff.sh`
  (amb_diff.c, a copy of tools/x87sem/difftest/player_native_diff.c with adapters giving the pure functions the guest's
  register inputs and leaving its register results and dead-stack scratch) compares them with the translated host objects
  on pointer-safe random inputs: **300 cases per control word (0x7F PC24, 0x27F PC53) each, 0 differ, PASS** (9.6 s).
  Deviation from the player harness, stated: the x87 status word's condition codes / exception flags and the state's x87
  flag bytes are not compared (TOP, the control word, the live x87 values, the host rounding mode, all registers, the
  arena, the stack and the writable sections are). Two things the random inputs taught: 0x42DB70 re-reads its own
  `push ecx` slot as the fild scratch, so when its pointer aliases that slot (random inputs only; the game passes a
  global) the loads must follow the guest's order (the core now takes the entry ESP and does); and the translated
  fnstcw/float scratch leaves the clamped c3's high half in [E-8] (adapter detail).
- **Found on the way:** 0x41F4E0's upload is ONE register, not four: the wrapper's +F4h is 0x866E30, 0x866DE0's twin with
  `push 1` (kind-0 return 0x866E52); the first build checked for 0x866DE0, so the native was never taken (the profiler
  showed `guest 0x42ba60` still at 192/frame: that is what the per-target lines are for). Now the constant-upload class
  grows by the 193 one-register uploads per frame (1,793 -> 1,986) and `guest 0x42ba60` is gone; guest callees 245 -> 52
  per frame (0x42B7E0 13, 0x41C9B0 misses 1, mode calls).
- **Exactness (VERIFIED, host):** `SERIAL=1 tools/chunkdraw/verify_long.sh 600 135` (fresh work dirs): 593 stage frames /
  2,990,735 records / 561 display passes identical (56 s); with `SA2V_CHUNKDRAW_PROF=1`: 594 / 2,998,843 / 562 identical
  (50 s). `make -C runtime test` 18,467 checks 0 failed; ARM compile -O3 -Wall -Wextra clean (49.7 KB text).
  Harness lesson (VERIFIED): with the Mac loaded (load 5-8: the whole-program rebuild + two harness processes) the
  parallel runs of verify_long are NOT deterministic: a mode 0 vs 0 control differed from stage frame 0 (r2/r4/r5 from
  pass 1: the loading frames took a different count, so the absolute-time input script hit different gameplay frames),
  while at load 3-4 the same control passes. A "differs from frame 0 with r2/r5" result is the environment; a difference
  that starts mid-run in r7 only is the code. Use `SERIAL=1` (one run at a time) when the machine is busy.
- **Host speed (min of 2 alternating, thread-CPU, mode 135, `SA2V_CHUNKDRAW_NOAMB=1` vs native):** GC path 0.868 -> 0.884
  and 0.795 -> 0.796 ms/frame: no host gain (within the +-0.02 noise), as for the lighting leaf: the host's x86c CALL
  round trips and dispatches cost tens of ns; on the Vita they are the 4.5 us (ESTIMATE -0.4 to -0.6 ms/frame there).
- Profiler note: the timer cost per read is now the best of 8 batches of 64 reads (a one-batch mean over-corrected
  the host's 0.1 us phases into negative sub-regions); on a fast host the `own:` sub-lines sit at the resolution limit
  (a 0.02 us region vs 0.05 us reads) and can still read slightly negative; the Vita's 1-5 us regions do not.
- Not covered: the guest's own callers of 0x41F4E0 (0x42C3F0's tail, 0x42C730) and 0x42BA60 outside the GC draw.

## 15. Round 10 (2026-10-27, prof helper): the profiler is compile-time (`-DSA2V_CHUNKDRAW_PROF=ON`)
- Why (lead's Vita bisect, VERIFIED, City Escape 110 s): the build that added only the profiler (a6c7a87, `chunkdraw_prof=0`)
  cost +0.3-0.5 ms/frame over 146a37e, and the leaf natives on top did not recover it. HYPOTHESIS: code growth in the
  per-set path (the A9's L1I is 32 KB; ~800 sets/frame): the `if (pf_cur)` sites and the inlined timing code.
- Now: every PF_/PS_ macro, the pf_ tables, the timer and the dump exist only with `SA2V_CHUNKDRAW_PROF_BUILD`:
  Vita `cmake -DSA2V_CHUNKDRAW_PROF=ON` (poc/sa2v-vita/CMakeLists.txt option, default OFF; appended to the source's
  COMPILE_DEFINITIONS next to SA2V_HAVE_CDX_41C150); host harness `tools/chunkdraw/build.sh` defines it unless
  `CDW_NOPROF=1`. The run.cfg key is still parsed in every build; without the define `sa2v_chunkdraw_prof_dump` prints one
  line, "chunkdraw_prof=N needs a build with -DSA2V_CHUNKDRAW_PROF=ON", so a mis-set run.cfg is visible in log.txt.
- **Text sizes (ARM, the game's flags -std=gnu11 -O3 -mcpu=cortex-a9, SA2V_HAVE_CDX_41C150):** 146a37e 31,396 B; HEAD
  production (profiler out, lighting + ambient leaves in) 37,858 B; diagnostic 49,722 B; bss 109,168 / 109,176 / 109,864.
  (The README's earlier "14.2 KB" was an -O2 figure; at -O3 the base is 31.4 KB, so the bisect's 14 -> 40 KB compares two
  flag sets; the like-for-like growth of the profiler build was 31.4 -> 39.8 KB.) `arm-vita-eabi-nm`: 0 pf_/ps_/mono_us
  symbols in the production object, 28 in the diagnostic one. Per function: the hot loop `sub_42bed0` 24,618 -> 24,990 B
  (+372: the two leaf call sites and the ambient dispatch); the growth is out-of-line leaves (cdw_ambient 4,052 B,
  cdw_4241e0 1,272, cdw_41f620 550, com.constprop clones) that run only when their state entries do.
- Nothing else in the per-set path grew since 146a37e that is not a feature: the NOLIGHT/NOAMB switches are research-only
  macros (0 in the game build), MEMDUMP is research-only; the merge/cskip paths are unchanged (measured earlier).
- **Exactness (VERIFIED, host):** production configuration (harness built with `CDW_NOPROF=1`, 0 pf_/ps_ symbols):
  `SERIAL=1 verify_long.sh 600 135`: 592 stage frames / 2,982,578 records / 560 display passes identical (61 s; a first
  attempt showed the harness's boot-divergence signature, see below); diagnostic configuration with
  `SA2V_CHUNKDRAW_PROF=1`: 593 / 2,990,735 / 561 identical (53 s). ARM compile of both configurations clean.
  `make -C runtime test`: 18,469 checks 0 failed, but test_optscreen FAILS at line 70 (`s.nrows == 8 + have_shadows`):
  that is someone else's in-progress, uncommitted options-table work (runtime/native/sa2v_options.c/.h modified in
  the tree; it passed in round 9), not the chunkdraw change.
- **Harness nondeterminism, pinned down (VERIFIED):** a mode 0 vs 0 control with this very harness, serial, load 2.6,
  differed from stage frame 0 with r2/r4/r5 differing from pass 1 (frame 5, a loading frame), while the mode 135 vs 0
  run before it was identical. So the signature "all frames differ from 0, memory from pass 1" is the harness (a
  boot/loading-time divergence that moves every heap pointer: r4 holds [0x1A557BC]/[0x1A557C0]), occurring in
  roughly 1 of 3 runs regardless of load; it is never evidence about the code. A code bug shows mid-run in r7 (or
  the stream) only, as the round-8 fxch bug did. On that signature, rerun; a pass is the proof.

## 16. Round 11 addendum (2026-10-27, prof helper): the backend split inside the COM classes (diagnostic build)
- In the diagnostic build (`-DSA2V_CHUNKDRAW_PROF=ON`) the profiler now replaces the front end's backend vtable
  (`sa2v_d3d9->be`, as the host STAGES=2 did) at the first sampled set with shims that time the inner entry and charge it
  to the COM class in flight: on the Vita with gxm_thread=1 that is the GXM submission thread's producer (the record into
  its ring and any wait for ring space), with gxm_thread=0 the GXM submission itself. New lines in the CHUNKDRAW PROF
  block: `DrawPrimitive    split: dispatch+front end X ms/frame (us/call), backend record Y ms/frame (us/call, calls)`
  (also `COM other` / `merge build` when their Lock/Unlock reach resource_update), then `backend shim installed (draw
  entry present, N shim entries); the state setters ... are front-end only` and `COM calls direct D/frame, through the
  dispatcher T/frame (... translated code runs only in the guest-callee phase)`. Only draws and resource updates reach
  the backend: SetTexture / SetSamplerState / SetRenderState / Set*ShaderConstantF / SetStreamSource / SetVertexDeclaration
  are shadowed in the front end and the backend sees the state at the draw, so their class time is dispatch + front end
  by construction. Translated code inside the COM classes: none (the dispatcher route, when taken, is the runtime's thunk;
  with bit 128 it is 0 calls/frame on the host), confirmed by the direct/dispatched counts.
- Host (mode 903, frames 606-905, `SA2V_PROF_NULLGFX=0 SA2V_CHUNKDRAW_PROF_THREAD=1` = the GXM submission thread with a
  null inner under the shim, the recorder's observers kept): DrawPrimitive 0.80 us/call = dispatch + front end 0.70 +
  record 0.07 (861 calls/frame); the host recorder has no draw entry of its own (it observes through on_call), hence the
  thread option for the host; the Vita needs nothing extra. The shims cost 2 timer reads per draw inside the sampled
  set (counted in the "reads per sampled set" figure and subtracted).
- Production build unchanged: all of it is under SA2V_CHUNKDRAW_PROF_BUILD; the production .text is byte-identical to
  round 10's (37,672 B of code, 37,858 B .text); the diagnostic object is 52,902 B.
- **What of the Vita's 12.67 ms is removable (classification for the user, HYPOTHESIS until the split run):** (a) work any
  renderer must do per mesh set: bind the texture + samplers and the vertex stream and submit the draw = on the Vita
  the backend-record part of DrawPrimitive (to be read from the new split line) plus a fraction of the front end's
  state handling (ESTIMATE 2-3 ms of the 4.6 ms COM total); (b) translation overhead: COM dispatch (small since bit 128),
  the D3D9 state shadow and its per-register compares (the rest of the COM classes, ~2-3 ms), the guest callees (0.98
  ms: 0x41C9B0 misses 0.39, 0x42B7E0 0.33), and (c) re-derivation per set that the game's own code does and the native
  copies: the display-list lookup (1.14 ms), the texture chain + wrapper caches (1.41), the draw replay's element/VB walk
  + merge-table probe (1.31), the decl rebuild (0.41), the state-list walk and handlers' native parts (2.5): about 6.8
  ms of (c) is the side table's and the handlers' target, (b) is the front end's, (a) stays unless the backend gets
  cheaper (indexed merged draws, fewer sampler words).

## 17. Round 11 (2026-10-27, chunkdraw helper): +2048 the per-node side table (CDW_NODETAB)
- **What it removes:** after the memo gives the display-list node, the hit path chased per mesh set: the list proxy and
  its target (the checked-iterator test, two dependent lines), then per element its list node (+8 record: decl object
  at +0, VB wrapper at +18h) and the VB wrapper (+0Ch D3D buffer, +4Ch primitive, +50h count, +54h stride): ~4-5
  dependent cold lines per node (section 13's HYPOTHESIS for the Vita's 1.38 us lookup + part of the 1.71 us replay).
  With bit 2048 a 64-byte table entry keyed by the node address (2,048 slots, 1,536 usable, 128 KB bss; it also holds
  bit 256's merged buffer, replacing the 88 KB merge table) records those words at the node's first replay in a cache
  epoch; later hits read one line and draw. The slow path (`cdw_nd_fill`: the checks, the walk, the fill) is out of line.
- **Why it is exact (disassembly, tools/binan/dis.py + E8/E9 and [r+124h] scans of .text, 2026-10-27):**
  - 0x41C8A0 (lookup): for a found key it replays every element with 0x41BE30(e, 1), stamps [node+2Ch] and returns 1;
    there is no failing branch. So 0x41C9B0's miss path (decode -> per-primitive draws -> one TRIANGLELIST element
    (record +4 = 3) and one TRIANGLESTRIP element (record +4 = 4), built at 0x41CD79-0x41CF7F) runs only for an absent key; each merged
    element gets its VB from 0x41BE30(e, 1) (0x41CFC1, 0x41CFFF) BEFORE 0x422590 copies the 1Ch-byte record into a
    list node, and 0x4210A0 (map operator[]) creates the key's node, into whose empty list 0x423920 splices them. A
    node's elements are therefore fixed when it is created (census: 1 or 2 elements, never more).
  - 0x41BE30(e, flag): with [e+18h] != 0 it only reads (flag 0: return; flag 1: the wrapper's +40h draw with [e],
    [e+18h], [vb+50h]). It writes the element only when [e+18h] == 0: the UP draw, then `new 5Ch` -> ctor 0x85EDA0
    (call at 0x41BEF1, the only one) -> [e+18h], 0x85EC90 (call at 0x41BF15, the only one), free [e+14h], [e+14h] = 0.
    The native takes a node only when every element has [e+18h] != 0, so a node it records is past that branch.
  - The VB wrapper (vtable 0x900488: deleting destructor 0x7098F0, size 0x85ED10, IsCreated 0x85ED00 = [+0Ch] != 0):
    0x85EC90 runs only when not created, writes +4Ch/+50h/+54h and +8, and gets +0Ch from the device holder's +124h
    ([0x1A55764]), whose only load in .text is 0x85ECBD (inside 0x85EC90; the other [r+124h] loads are unrelated
    structs). No lost-device method exists, the source data is freed after the fill (nothing could rebuild it), and the
    port's TestCooperativeLevel returns D3D_OK always and its Reset keeps every resource (runtime/d3d9/sa2v_d3d9.c).
  - The map 0x1AF10C4 is referenced only by 0x41C150, 0x41C8A0, 0x41C9B0 and the static constructor/destructor
    (0x8700C1, 0x870461); 0x41C150 destroys every node, element and VB wrapper and is hooked (the epoch, the table
    cleared, merged buffers released). The declaration [a1+1Ch] is still read at every draw (not cached).
  - Empirical check (research build): `SA2V_CHUNKDRAW_NDCHECK=1` re-walks every table hit and compares the words: see
    below. Without bit 2048 the walk runs every hit and bit 256's held entry is re-checked (the round-6 rule).
- **Also in this round:** without bit 2048 a node of one or two elements is now drawn from the words the walk already
  read (no second walk through 0x41BE30's reads); `cdw_draw_vb`, `cdw_ambient`, `cdw_mg_build` and the bit-32 look-ahead
  are out of line; bit 32 (prefetch, a Vita dead end: +0.3 ms) gained a texture-chain look-ahead (the next set's
  state-8 chain [[[0x2670544]+20h]]+12*idx+8 -> tex -> tx -> wrapper -> D3D texture, one load + prefetch per step
  between this set's phases; loads only). It stays off in play; it is in one out-of-line call per site.
- **Exactness (VERIFIED, host, `SA2V_NO_PREEMPT=1`, serial, fresh work dirs):** `verify_long.sh 600 2183` (135+2048 vs 0):
  593 stage frames / 2,990,735 records identical, 561 display passes identical; `verify_pair.sh 600 903 2951`: 592 /
  2,262,627 / 560 identical; `verify_pair.sh 600 1927 3975` (translucent merge too): 593 / 2,260,662 / 561 identical;
  across builds (`BIN_A=` a harness built at HEAD 87125bd): HEAD 903 vs this 903: 594 / 2,274,321 / 562 identical; HEAD
  391 vs this 2439 (the lead's A/B pair): 593 / 2,853,847 / 561 identical (twice; a first try showed the harness
  signature below). `SA2V_CHUNKDRAW_NDCHECK=1` (mode 2951 and 3975, frames 120-1320): 802,252 table hits re-walked, 0
  mismatches; the table held 572 nodes at frame 1320 (37 % of the usable slots; a node that finds no slot is walked as
  before). Software render (tools/census/render_frame.py) of frames 300 and 600, mode 903 vs 2951: PNGs byte-identical
  (249 draws / 4,413 triangles; 971 / 16,360). `make -C runtime test`: 18,467 checks, 0 failed.
- **Harness determinism, new finding (VERIFIED):** today even a mode 0 vs 0 or 903 vs 903 control differed from loading
  frame 20 on (first differing record: a D3DX texture load whose source pointer is a guest heap address; every later
  heap pointer moves): the loading thread and the main thread interleave by the host's 4 ms preemption ticker. With
  `SA2V_NO_PREEMPT=1` (tools/profile/prof_glue.c: no ticker thread; switches only at blocking points) the controls pass
  (verify_long 600 0: 593 frames / 2,990,735 records / 562 passes identical) and so did 8 of 9 runs above (the 9th
  showed the frame-20 signature: rerun). Caveat: without the ticker a run can livelock when the main thread polls the
  sound middleware (0x82F6C0/0x8354E0 under sa2v critical sections, `sample` of the stuck process): mode 903 with a
  .gz or plain-file recorder stopped at stage frame ~163 four times out of four (a HEAD build in the same setup did not:
  the outcome follows the host timing; the FIFO runs of the same mode completed 600 frames, and HEAD 903 vs this 903
  are identical). So: verify with NO_PREEMPT and a short MAX (run_prof's 5th argument); record for render_frame with the
  ticker on. verify_pair.sh's runs now stop at 300 s (was 900).
- **Sizes (ARM, the game's flags -std=gnu11 -O3 -mcpu=cortex-a9 ..., SA2V_HAVE_CDX_41C150):** production .text 37,908 B
  (round 10: 37,858), the hot loop `sub_42bed0` 22,002 B (round 10: 24,990; the WIP before the out-of-line look-ahead:
  24,360; inlined look-ahead alone was +1,944 B), `cdw_nd_fill` 1,574 B and `cdw_mg_build` 1,112 B out of line; .bss
  150,208 B (+41,032: the 128 KB table replaces the 88 KB merge table). 0 pf_/ps_/mono_us symbols. Diagnostic
  (-DSA2V_CHUNKDRAW_PROF_BUILD) .text 52,484 B, sub_42bed0 28,548 B.
- **Host speed (tools/chunkdraw/ab.sh, thread CPU, City Escape frames 605-1205, min of 4 alternating runs; new
  BIN_BASE= option runs the base side on another build):** same build, 391 vs 2439: GC path 0.791 -> 0.770 ms/frame
  (-2.7 %, every rep lower), display 1.918 -> 1.894; HEAD 391 vs this 2439: 0.785 -> 0.768 (-2.2 %); HEAD 391 vs this
  391 (bit off): 0.788 -> 0.804 (+2 %, inside the +-0.02 run noise; the out-of-line slow path is one more call per hit
  on the host's -O1 build); 391 vs 423 (bit 32 + look-ahead): 0.794 -> 0.801 (no gain). The host's latency is not the
  A9's: Vita UNVERIFIED. Expectation (ESTIMATE): the Vita's lookup 1.14 ms + replay 1.31 ms carry ~4-5 dependent misses
  per set that the table removes, 0.5-1.5 ms/frame.
- **Vita A/B for the lead:** run.cfg `chunkdraw=391` (play) vs `chunkdraw=2439` (391 + 2048), same eboot, A-B-A-B; also
  worth one run of this eboot at 391 against the installed HEAD 8e6e234 eboot at 391 (the bit-off path changed: smaller
  hot loop, out-of-line fill). Bit 32 stays off (dead end; its look-ahead is out of line and only runs with it).

## 18. Round 12 (2026-10-27, chunkdraw helper): +4096 direct front-end entries (CDW_FE, needs 128)
- **Why (lead's Vita split, evidence/cdwprof-split, 391 prof 1/8):** DrawPrimitive 4.04 us = dispatch + D3D9 front end
  1.70 + GXM record 1.65; the setters are front-end only (SetTexture 1.03 us x 654, SetSamplerState 0.45 x 763,
  Set*ShaderConstF 0.61 x 1,786, SetStream/VtxDecl 1.23 x 776 per frame), ~4.4 ms/frame of front end + call mechanics
  for methods whose bodies are a compare and a bind. HYPOTHESIS: most of it is the call mechanics and the handle
  resolution, not the shadow itself. This bit is the small representative step before any direct-GXM work.
- **What:** runtime/d3d9/sa2v_d3d9.c now has the bodies of SetRenderState, SetSamplerState, SetTexture,
  SetStreamSource, SetVertexDeclaration, Set{Vertex,Pixel}ShaderConstantF and DrawPrimitive as exported functions
  (`sa2v_d3d9_fe_*`, sa2v_d3d9.h); the COM methods are one-line wrappers around them, so both routes run the same code
  (state shadow, dirty bits, refcounts, backend draw). With bit 4096 the native's `com()` calls them directly for those
  eight methods under exactly com_fast's conditions (device object and method resolved once per slot, object live,
  vtable entry unchanged, no trap / trace / glue clock; own-core mode: the method unlocked-eligible and no `after` hook;
  host / non-own mode: the same runtime bookkeeping and the `after` hook, so the recorder sees every call). Texture
  and declaration handles are resolved to front-end ids through a 256-entry cache (3 KB) keyed by guest address +
  kind, valid while the new `d->res_gen` holds (bumped when a texture, VB or declaration is destroyed; a create cannot
  change the object at a live address); a handle the method would refuse goes the COM way (same failure counts).
  Vertex buffers are resolved per call as the method does (every element has its own VB: ~1,000 distinct per frame
  thrashed a cache of that size: 643k misses in 1,300 frames vs 67k with textures/decls only, 93 % hits).
- **Exactness (VERIFIED, host, NO_PREEMPT, serial, retried on the loading-frame-20 signature):** verify_pair 600:
  391 vs 4487 (391+4096): 592 frames / 2,846,122 records / 560 passes identical; 2439 vs 6535: 593 / 2,853,847 / 561
  identical; across builds, round 11's harness at 391 vs this one at 391 (the refactored COM methods): 594 / 2,861,527 /
  562 identical. The recorded stream is identical by design here (the `after` hook runs), so these are full-stream
  checks. `make -C runtime test` 18,469 checks 0 failed. Counters (`SA2V_CHUNKDRAW_STATS=1`, mode 6535, frames 0-1320):
  4,972,368 calls taken, 66,575 id resolutions, 0 refused; the diagnostic build prints the same in its CHUNKDRAW PROF
  block ("bit 4096 direct front-end entries since start").
- **Sizes (ARM, game flags):** production .text 40,024 B (+2,116: `cdw_fe_call` 1,580 B out of line), hot loop
  sub_42bed0 22,150 B (+148 over round 11, still < round 10's 24,990), .bss 153,280 (+3,072 id cache); diagnostic .text
  54,552 B. sa2v_d3d9.c compiles clean (-O3 -Wall -Wextra).
- **Host speed (ab.sh, min of 4, thread CPU, loaded Mac):** GC path 2439 -> 6535: 0.814 -> 0.802 ms/frame (-1.5 %);
  391 -> 4487: 0.832 -> 0.820 (-1.4 %). The host's call mechanics are cheap; the Vita's per-call cost is what the bit
  tests: Vita UNVERIFIED, ESTIMATE (the coordinator's) 2-3 ms of the 4.4; mine is lower (0.5-1.5 ms) because the
  shadow compare, the refcount lines of bind_swap and the GXM record stay.
- **Vita A/B for the lead:** `chunkdraw=2439` vs `chunkdraw=6535` (both with the side table), or `391` vs `4487`
  (without); the diagnostic build with `chunkdraw_prof=8` shows the per-class us/call directly (compare
  evidence/cdwprof-split). Not covered: the merged buffer's CreateVertexBuffer/Lock/Unlock (rare, COM way), guest
  callers outside the native.

## 19. Round 13 (2026-10-27, chunkdraw helper): the Vita verdict on 2048 / 4096, host-build fix
- **Vita (lead, evidence/ab-r12, City Escape 110 s, GPUSTAT wall / steady mean / 1 % low):** 391 45.1 / 50.9 / 6.7 and
  44.9 / 50.9 / 7.6; **2439 43.8 / 49.8 / 7.8** (side table: -1.2 ms, A-B-A-B repeat pending); **4487 46.1 / 51.8 / 7.7**
  (bit 4096 alone: ~+1 ms); 6535 46.1 / 50.6 and 45.9 / 50.9 (4096 cancels 2048's gain); the 8e6e234 eboot at 391: 44.8
  (the round-11 bit-off path costs nothing). **Bit 4096 is rejected as is; keep it off.**
- **Why 4096 is slower: not decided from the code (HYPOTHESIS list).** On ARM the route is shorter in calls than the old
  one (com -> cdw_fe_call -> fe body, vs com -> com_fast -> m_* wrapper -> fe body), so the call mechanics are not it.
  What it adds per call: cdw_fe_call itself (1,580 B out of line, 9-register frame, 8 arguments with 4 on the stack,
  an 8-way method filter before the work), two loads into otherwise untouched lines of large structs (c->d3d9 at
  +0x2452C into sa2v_com, d->res_gen at +0x9570C into sa2v_d3d9), the 3 KB id cache (7 % misses = full resolution plus
  the cache write), and a second hot copy of the front-end bodies' entry code beside the m_* wrappers the rest of the
  display pass still uses (the hot loop is already 22 KB of the A9's 32 KB L1I). Either the COM classes themselves got
  dearer (the route) or everything else did (I/D-cache displacement); the diagnostic build tells which.
- **The deciding Vita run:** diagnostic eboot (`-DSA2V_CHUNKDRAW_PROF=ON`), `chunkdraw_prof=8 prof_from=30`, once at
  `chunkdraw=2439` and once at `chunkdraw=6535`. The profiler times `com()` as a whole whichever route (PF_COM_BEGIN/END
  wrap the bit-4096 branch too), the backend shim covers its draws, and the block prints `bit 4096 direct front-end
  entries since start: calls, handle resolutions, refused`. Read: if the SetTexture / SetSamplerState / constant /
  SetStream classes get cheaper per call but `own bookkeeping`, `lookup/memo` or the remainder grow, it is cache
  displacement (then: inline the fe bodies into one compact switch-free path per call site, or drop the id cache); if
  the COM classes themselves get dearer, it is the route (the extra struct lines / id cache), and bit 4096 is not
  worth more work.
- **Host-build fix:** `struct cdw_nd_elem` (and `CDW_NODETAB`, a forward `struct cdw_nd`) moved out of the
  `CDW_HAVE_MEMO` block: the host builds that compile sa2v_chunkdraw.c without SA2V_HAVE_CDX_41C150 / CDW_RESEARCH
  (objprof, dispprof: runtime/Makefile NATIVE with plain flags) failed at HEAD 33760b2 with "array has incomplete
  element type" (reproduced with clang -fsyntax-only, VERIFIED); now clean with no define, with SA2V_HAVE_CDX_41C150
  and with CDW_RESEARCH; the ARM production .text is byte-identical to round 12's.

## 20. Round 14 (2026-10-28, land-table FPS helper): +8192 keyed side table (CDW_KEYTAB), +16384 predicted texture-chain prefetch (CDW_TEXPF)
- **Choice (task 1 of the brief):** the redundant-call route is closed by evidence already on file (README 11, host census):
  SetTexture / SetSamplerState / SetStreamSource reach the front end 0 % redundant (the device wrapper's caches
  [dev+F8h] / [dev+138h] / [dev+64h] already drop equal values before com()); only the constant uploads were redundant
  and bit 512 skips them (a Vita 0). Bit 4096 is not retried. So this round removes dependent cold loads in the per-set
  path instead, calibrated on bit 2048's Vita result (-1.2 ms for ~4.6 dependent cold lines per set x ~830 sets:
  ~0.3 us per removed dependent line per set, ESTIMATE).
- **+8192 (CDW_KEYTAB, needs 2048 + 4):** the side table slotted and matched by the display-list address (the key the
  map lookup takes, read from the mesh set) instead of the node address. The 2048 hit chased memo slot -> node (+0Ch key,
  +31h nil: the memo's re-check) -> table entry by node address: three dependent lines before the first draw. With 8192
  the key gives the entry in one probe (home slot inline, the rest of the linear probe out of line); the node line is
  only written (the +2Ch frame stamp, a store: no dependent stall). A miss in the keyed table falls back to the memo /
  lower_bound and fills the keyed entry (cdw_nk_find, out of line). Exact because within a map epoch key -> node cannot
  change (README 17: nodes are created only for absent keys, std::map nodes never move, destroyed only in the hooked
  0x41C150, which zeroes the table and moves the epoch). Research check: SA2V_CHUNKDRAW_MEMOCHECK=1 now re-walks the map
  on every keyed hit too.
- **+16384 (CDW_TEXPF, loads/prefetches only):** a 16 KB table keyed by the state-8 texture-list entry address keeps the
  addresses the chain reached last time (tex, tx, w = [tx+20h], the second texture's tl+4*ti and tex2); on the next
  state-8 change of that entry the 4-6 lines are prefetched at once, then the unchanged code walks the chain (the
  dependent misses overlap instead of queueing). With 8192 it also prefetches the keyed entry's two lines before the
  state-list walk. A stale prediction prefetches a useless line; nothing is written but the table. Unlike bit 32 (Vita
  +0.3 ms: a one-set look-ahead walked step by step, five out-of-line calls per set) it is one call before and one
  after a state-8 handler, and issues independent loads.
- **Decl rebuild memo: not worth it (VERIFIED host count):** 0x41BAD0 runs 205-226 times/frame but the declaration
  manager holds 7 records and the scan compares 4.9 per call (`CHUNKDRAW decl scan` research line).
- **Exactness (VERIFIED, host, NO_PREEMPT, serial, harness rebuilt with CDW_NOPROF=1):** `verify_pair 600`: 2439 vs 27015
  (2439+8192+16384): 597 stage frames / 2,884,667 records identical, 565 display passes identical (3rd try; tries 1-2
  showed the loading-frame-20 signature); 2439 vs 10631 (+8192 alone): 595 / 2,869,251 / 563 identical (1st try).
  Harness note (VERIFIED 2026-10-28): the frame-20 signature is the environment even with NO_PREEMPT on a loaded Mac:
  four 30-frame runs gave frame 20's hash fe03d68f for 10631, 2439, 10631 and 065e272d for 2439 (a mode 2439 vs 2439
  control passed 598 / 2,892,398 / 566 once); the differing record is the D3DX texture load. Retry on that signature
  (work/fps-helpers-20261028/landtable/verify_retry.sh does). In-process checks, mode 27015, frames 120-1320
  (`SA2V_CHUNKDRAW_MEMOCHECK=1 NDCHECK=1`): 802,252 table hits re-walked, 0 node-word mismatches; every keyed hit's node
  equal to the map walk's (0 memo/keytab mismatches); 572 entries at frame 1320. Software render (render_frame.py,
  ticker on, ABSIN=1) frames 300 and 600, 2439 vs 27015: PNGs byte-identical (frame 600: 971 draws / 16,360 triangles).
  `make -C runtime test` 18,467 checks 0 failed.
- **Counts (host, per frame, frames 605-1205):** 806-852 mesh sets, 804-851 cache hits, 805-851 of them answered by the
  keyed table in one probe (the memo-hit counter, which now counts keyed hits; earlier logs without 8192 show 784-825 memo hits), 1.1-1.4 misses (guest),
  814-861 draws (206 merged), guest handlers 38, D3D9 call stream unchanged by both bits (identical streams above).
- **Sizes (ARM, game flags, SA2V_HAVE_CDX_41C150):** .text 40,210 -> 41,886 B; hot loop sub_42bed0 22,150 -> 22,716 B
  (+566: the keyed probe and the two state-8 call sites; a first version that inlined the probe loop and the fill was
  23,914 B, so cdw_nk_probe 424 B, cdw_nk_find 542 B, cdw_tp_pf 94 B, cdw_tp_put 104 B are out of line); .bss +16 KB
  (cdw_tp). 0 pf_/ps_/mono_us symbols; diagnostic build .text 58,302 B.
- **Host speed (ab.sh, thread CPU, BASE=2439, Mac at load 4.5-9 with two other helpers):** min of 2: 10631 GC 1.629 ->
  1.732; 27015 1.699 -> 1.672; min of 3: 27015 1.604 -> 1.556 ms/frame. The run-to-run spread is +-30 % (1.48-2.56):
  no host signal either way, and the host's caches are not the A9's (the bits target dependent miss latency). Vita UNVERIFIED.
- **Vita A/B for the lead (City Escape 110 s, A-B-A-B):** `chunkdraw=2439` vs `chunkdraw=10631` (+8192) vs
  `chunkdraw=27015` (+8192+16384). ESTIMATE (round 11's calibration, ~0.3 us per dependent cold line per set): 8192
  -0.2 to -0.4 ms (memo slot + node line off the chain, ~830 hits); 16384 0 to -0.7 ms (650-770 state-8 changes x 2-3
  overlapped misses; counter-evidence: bit 32's prefetch was +0.3 ms, so it may be 0 or slightly worse). Also one run of
  this eboot at 2439 against the installed one at 2439 (the hot loop grew 566 B; bit-off path otherwise unchanged).
- Build note: tools/chunkdraw/build.sh compiles with -P${CDW_JOBS:-2} (was -P4; three helpers share the Mac). This round's
  harness linked a HEAD copy of runtime/native/sa2v_native_snd.c (the tree's in-progress copy duplicates sub_832970 with
  sa2v_native_misc.c), so the sound helper's edits are not in these runs.

## 21. Round 15 (2026-10-28, dlmiss helper): why 0x41C9B0 misses recur, +32768 native flag-0 display-list draw (CDW_DLNAT)
- **Census (VERIFIED, host, research `SA2V_CHUNKDRAW_MISSLOG=1`: one line per guest 0x41C9B0 run with key, size, the
  cache flag [0x93BEB3], the model, key in the map before/after):** mode 10631, frames 600-1320: 945 misses = 342 new keys
  (flag 1, inserted, never seen again: bursts of 1-160 when objects load, e.g. frames 791 and 1227) + 603 with the flag 0
  (13 display lists of two models 0x010C4C04 / 0x010CB39C (+0x010C4BA8), 7-13 per frame while on screen, frames 884-948 and
  1120-1122; ABSIN=1 run: 7-34 per frame over frames 889-1121). No 0x41C150 clear in steady play, no churn: the map
  and the keyed table keep every entry. So the recurring misses are not cache misses at all: the game's queued deformed
  model draws 0x494890 / 0x494980 (from the flush loop 0x493A90) and 0x56AF60 point the model's vertex chunks (type 3 /
  0A6h, 5 / 38h) at per-draw vertices in a ring buffer ([1A5A3D4] + [1A5A3DC]), clear [0x93BEB3] around 0x42B5A0 and
  restore it: 0x41C9B0 then decodes the GX list and draws each primitive with DrawPrimitiveUP (0x41C070), caching
  nothing. A cache would be wrong there (the vertices change per draw); a bigger or associative cache gains nothing.
- **Host profile of that path** (50 us sampling, frames 884-948, 41 samples): decode loop 41 %, per-vertex texture
  coordinates 0x41BC60 39 % (both translated, x87), list ctor 0x421030 10 %, 0x41C070 + DrawPrimitiveUP 5 %.
- **+32768 (CDW_DLNAT, needs CDW_GC):** `cdw_41c9b0_nc` = 0x41C9B0 for flag 0, step for step (comment above the
  function): the guest's own 0x41C8A0, 0x421030, 0x41C070 per primitive and the destructor's frees 0x7A5974 are called
  as the guest calls them (same stack slots, return addresses, register values), the decode loop and 0x41BC60 are C
  (fld/fstp copies with cdw_x87_quiet; texture coordinates trunc(i16 * 2^-k) then float(i16 * [0x9057C0]), all exact
  products, one rounding); every global, staging-buffer word and frame local the guest leaves is written. Refused
  (guest runs): an opcode other than 0/90h/98h, [1D19BA4] = 0 (x87 ftol path). The miss call of the hot loop is out of
  line (`cdw_miss_call`): sub_42bed0 stays 22,716 B (ARM, game flags).
- **Exactness (VERIFIED, host, NO_PREEMPT, ABSIN=1):** `verify_pair 1300` 10631 vs 43399 (10631 + 32768): 1,314 stage
  frames / 8,756,566 records identical, 1,282 display passes identical; the ABSIN census of 43399 shows 3,855 flag-0
  draws done natively in those frames, 0 refused. Final build (miss call out of line) re-run against the saved 10631
  hashes (work/fps-helpers-20261028/dlmiss/verify_one.sh): 1,311 / 8,723,164 / 1,279 identical. Software render
  frames 300, 600, 950, 1000, 1050 (flag-0 draws on screen at 950-1050), 10631 vs 43399: PNGs byte-identical.
  `make -C runtime test` 0 failed.
- **Speed (host, one run each, noisy):** miss path frames 905-1205 0.057 -> 0.015 ms/frame (1.4 misses/frame, part new keys).
  Vita UNVERIFIED. ESTIMATE: the Vita's 3.3-3.7 misses/frame x 145-178 us (0.49-0.59 ms) are flag-0 draws (they recur;
  new keys do not, HYPOTHESIS); removing the decode + 0x41BC60 share (80 % on the host, likely more on the A9 where
  translated x87 is dearer) saves 0.35-0.5 ms/frame; left: 0x41C070's DrawPrimitiveUP and the list alloc/free per call.
- **Vita A/B:** `chunkdraw=10631` vs `chunkdraw=43399`, City Escape 110 s A-B-A-B; with `chunkdraw_prof` the guest
  0x41c9b0 row should fall to the new-key misses only.

## 22. Phase 2f (2026-10-28, 2f helper): +262144 native display-list walk (CDW_WALK), +524288 exact frustum cull (CDW_CULL)
- **+262144:** runtime/native/sa2v_walknat.c = x86c output of 0x470010 and its child walkers 0x46F920..0x46FAB0
  (tools/x87sem/difftest/walk_native_gen.sh), behind the wrapper sub_470010 (translated body linked as tsx_470010: Vita
  tools/vita_p2_obj.sh -> build/sa2v-vita/walk/tsx_470010.o, CMake links the native only when it exists; host build.sh
  patches the Mach-O name). Same calls in the same order with the same frames; callbacks through the dispatcher; nothing
  skipped. Difftest tools/x87sem/difftest/walk_native_diff.sh (random lists with children, self-unlinking callbacks,
  callbacks that change [0x174AFFD] / [0x1DD92A0] / [0x1A5A3D0] / list heads, sNaN at [0xB087CC]): 0 differ at PC24 / PC53,
  202 / 202 labels, 8 / 8 mutants fail. Host verify_pair 10631 vs 272775: streams and render-state memory identical.
- **+524288:** runtime/native/sa2v_cull.h (contract and proof). A DrawPrimitive of the native GC draw (cdw_draw_vb, and the
  packet replay pk_call_do) is skipped when its fetched vertices' box is strictly outside one of x = +-w, y = +-w, w < 0
  for the bound program's position slice (affine in POSITION, analysed from the tokens; 5507 / ecae / 096c / 4d21 pass)
  with a margin of max(2^-12, depth x 2^-21) of the computation's magnitude, only on the back buffer with the full
  viewport. Skip = the call takes its normal route with d->cull_req armed: sa2v_d3d9_fe_draw / pk_draw_packet skip the
  backend draw, stats and dirty clear and return 0; the recorder's `after` hook drops the call. Front end: per-buffer
  Unlock generation `wgen` (box cache validity). Verification: runtime/tests/test_cull.c (in `make test`),
  tools/chunkdraw/cull_verify.sh (stream_cull_cmp.py + software renders + memhash), tools/gpu2/pixcov.py (branch p2f-gpu)
  on the kept stream: culled draws cover 0 pixels. Host research: env SA2V_CULL_STATS=N prints `CHUNKDRAW CULL` lines.
