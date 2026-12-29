# runtime/: Win32 import layer for the sa2v translator (runtime-plan steps 1, 3, 4 and 5)

Plain C99, host-testable (clang on the Mac), Vita-compilable (`arm-vita-eabi-gcc -c`). No pthreads, no POSIX, no
`__int128` in the core (threads and files live behind `platform/`); guest addresses are `uint32` offsets from `memory` (the lifted function's second argument).
Parts are ported from OpenSA2 (GPL-3.0, (C) 2026 kittycache); `crt/opensa2/` holds six of its files unchanged
(Wine locale + code page 1252/936 tables, see `crt/opensa2/COPYING.txt`).

## Layout
| Path | What |
|---|---|
| `imports/sa2v_rt.h` | public API: the 251-row table type, `sa2v_rt` state, hooks, guest-memory helpers, compact-map constants |
| `imports/sa2v_import_table.c` | GENERATED (`make gen`, `tools/gen_import_table.py`): dll, name, argc, calling convention for all 251 imports, in `imports.tsv` order = slot number |
| `imports/sa2v_import.c` | dispatcher `sa2v_import_call(state, memory, slot)`, binding, traps, trace, handles, arena |
| `imports/sa2v_state.h` | EAX/ESP offsets from `build/x87sem/offsets_{host,vita}.h` |
| `crt/sa2v_core.c` | errors, process, startup/env, version, modules + `GetProcAddress`, TLS/FLS, interlocked, std handles, Global/Local mem, heap API |
| `crt/sa2v_heap.c` | segregated-fit boundary-tag allocator inside the guest window |
| `crt/sa2v_sync.c` | critical sections, events, mutex, waits, Sleep (single-lock scheduler objects) |
| `crt/sa2v_time.c` | GetTickCount, QPC, FILETIME, winmm timers on a pluggable clock |
| `crt/sa2v_locale.c` | MultiByteToWideChar / WideCharToMultiByte (1252, 936), GetStringType, LCMapString, GetLocaleInfo, CompareString, EnumSystemLocalesA |
| `crt/sa2v_misc.c` | Steam + SteamMetrics stubs, constant user32/ole32/advapi32/shell32 stubs, BSTR |
| `crt/sa2v_sync.c` (step 4) | also PulseEvent, ReleaseMutex, Create/ReleaseSemaphore, WaitForMultipleObjects (any/all), SwitchToThread; waits keep a deadline across wake-ups |
| `sched/sa2v_sched.[ch]` | guest threads under one baton (only one runs), round-robin hand-off, per-thread host stack size, timer thread for `timeSetEvent`, deadlock = trap by name |
| `files/sa2v_vfs.[ch]` | VFS: lexical path normalisation, case-insensitive resolution, read-only game root + writable save root (copy-up), merged directory listing |
| `files/sa2v_files.c` | Win32 file API (CreateFileA/W, ReadFile, WriteFile, SetFilePointer, GetFileSize, SetEndOfFile, FlushFileBuffers, SetFileTime, FindFirst/Next/Close, GetFileAttributesA, CreateDirectoryA, DeleteFileA, MoveFileA, PathFileExistsA) |
| `com/sa2v_com.[ch]` | COM method thunks (range `0x210000..0x214000`), per-type vtables, objects, `sa2v_thunk_dispatch` (imports + COM), CoCreateInstance class registry |
| `com/sa2v_steam.c` | ISteamApps/User/Utils/Friends/UserStats as thiscall COM objects + the five getters |
| `window/sa2v_window.[ch]` | user32 window/message model (39 imports), virtual queue, timers, quit request; `sa2v_format.c` = wvsprintfA |
| `input/sa2v_input.[ch]` | xinput1_3 ordinals 2/3/4, dinput8 `DirectInput8Create` + keyboard/mouse COM devices, Vita pad mapping, scripted pad source |
| `audio/sa2v_audio.[ch]`, `sa2v_dsound.c`, `sa2v_xaudio2.c`, `sa2v_audio_vita.c` | audio front end, silent first (runtime plan step 6): `dsound!Ordinal#11` -> IDirectSound8/IDirectSoundBuffer8; `CoCreateInstance(XAudio2 2.6)` -> IXAudio2, mastering voice, source voices; `sa2v_audio_backend` mixer interface + null backend; sceAudioOut backend = compile-only stub |
| `d3d9/sa2v_d3d9.[ch]` `sa2v_d3dx.c` `sa2v_gfx_record.c` | D3D9 front end (see below): COM objects, state shadow, backend interface, null + stream-recording backends, d3dx9_42 imports (DDS/TGA/BMP decode, CTAB) |
| `platform/` | `sa2v_clock_{posix,vita}.c`; `sa2v_plat.h` + `sa2v_plat_{posix,vita}.c` (threads, binary semaphores, sleep, FPSCR); `sa2v_fsb_{posix,vita}.c` (file backend: POSIX / sceIo); `sa2v_pad_{posix,vita}.c` (pad source: none / sceCtrlPeekBufferPositive) |
| `tests/test_runtime.c` + `test_sched.inc` + `test_files.inc` + `test_ui.inc` | 7.9k checks: the dispatcher with a fake guest stack, multi-thread scheduler tests (each guest thread has its own register state), VFS scenario on a case-sensitive in-memory backend AND on a temp directory with the POSIX backend |

## Scheduler (runtime plan step 4)
`sa2v_sched_cfg_default(&c); c.run = <translator glue>; sa2v_sched_init(&s, &rt, &c); sa2v_sched_attach_main(&s);` installs
`rt.hooks.{block,wake,create_thread,thread_ctl,exit_thread,timer_arm}`. `c.run(rt, thread, guest_stack_top, fn, nargs, args, ctx)` is
what the translator provides: run guest code (thread entry, timer callback) on that thread's guest stack and return EAX.
- One baton: each guest thread is a host thread parked on its own binary semaphore; the running thread hands the baton to the next
  READY slot (round-robin in slot order) only inside Sleep/yield, waits, EnterCriticalSection contention, SuspendThread(self) and
  thread exit. No preemption, so an interleaving is a function of the program. `rt->cur` always names the running thread.
- Host stacks: `worker_stack_bytes` default 256 KiB, `main_stack_bytes` default 2 MiB (`sa2v_sched_run_main` runs thread 0 on a
  thread of that size), `s->next_stack_bytes` overrides the next CreateThread once. Guest stacks: 128 KiB slots (`guest_stack_*`).
  Threads are limited to 16 slots (15 workers + main; the timer thread takes one); finished slots are reused.
- Time: with the default virtual clock the clock only jumps (to the earliest deadline) when no thread is runnable; with
  `rt.clock = sa2v_clock_posix` / `sa2v_clock_vita` the scheduler really sleeps. `max_idle_virtual_us` (1 h) stops a periodic timer
  from advancing virtual time for ever. Nothing runnable and no deadline = `SA2V_WAKE_NEVER` = the caller traps by name.
- `timeSetEvent`: one internal timer thread (slot) fires due timers: function callbacks via `c.run(fn, 5 args)`, EVENT_SET/PULSE flags
  via the event code. Missed periodic ticks are dropped.
- FPSCR: `sa2v_plat_fp_init()` clears FZ (bit 24) and DN (bit 25) on every guest thread (entry, attach_main, run_main). Compile-checked
  only; the Vita result is UNVERIFIED (the host build returns 0).
- Not modelled: priorities/affinity (stubs), TerminateThread, abandoned mutexes, WaitForMultipleObjects on more than 64 objects,
  overlapped I/O, APCs. A mutex whose owner exits stays owned.

## File system (runtime plan step 4)
`sa2v_vfs_init(&v, &sa2v_fsb_posix | &sa2v_fsb_vita, "C:\SA2", game_root, save_root); sa2v_vfs_attach(&v, &rt);`
- Guest paths are normalised lexically (no realpath/lstat anywhere): `/` and `\` fold, `.`/`..` resolved, drive letters other than the guest
  drive, UNC, `..` past the root and absolute paths outside `C:\SA2` are ESCAPE; device names, `* ? : " | < >` are BAD. Relative
  paths are relative to `C:\SA2` (attach sets `rt->cwd` and `rt->exe_path` under it).
- ESCAPE traps by name ("CreateFileA: guest path ... leaves the installation") and never reaches the backend; `v.escape_traps = 0` makes it a plain
  ERROR_ACCESS_DENIED. BAD/ambiguous-case answer ERROR_INVALID_NAME.
- Reads: save root first, then game root. Anything that can change a file goes to the save root; a game file opened for write without truncation is
  copied up first (spelling of directories and file kept from the game root). The game root is never opened for writing.
- Case: exact spelling, else a scan of the directory for an ASCII case-folded match; two host entries differing only in case = ambiguous.
- Listing merges both roots (save wins), sorted case-blind, `.`/`..` in subdirectories. Attributes: 0x10 directory, 0x20 file.
- Simplifications: no whiteouts (deleting a save-root copy of a game file lets the game copy show through again; deleting a game-only file is
  ACCESS_DENIED); one current directory; no overlapped I/O (traps); FindFirst lists a whole directory at once (up to 4096 entries); CreateFileW
  narrows UTF-16 to ASCII; sceIo backend: SetEndOfFile only at the end, mtime assumed UTC, **UNVERIFIED on device**.

## Window, COM thunks, Steam, input (runtime plan step 5)
Attach what the build needs (each is caller-provided storage, nothing is allocated): `sa2v_win_attach(&w, &rt)`, `sa2v_com_attach(&c, &rt, 0)` (vtables + objects in `SA2V_SCRATCH_BASE`,
`SA2V_COM_BYTES` = 6 KiB), `sa2v_steam_attach(&st, &c)`, `sa2v_input_attach(&in, &rt, &c); sa2v_input_set_pad_source(&in, sa2v_pad_platform_read, NULL)`. Unattached, those imports trap by name (HOOK class).
**The translator glue must:** (1) route a call/jmp to any address in `0x200000..0x201400` (imports) or `0x210000..0x214000` (COM) to `sa2v_thunk_dispatch(state, memory, target)`
(it returns the guest PC to continue at, like `sa2v_import_call`); (2) provide `hooks.guest_call` (stdcall guest function on the calling guest thread, returns EAX).
- **COM thunk design.** Type `t`, slot `s` = thunk address `0x210000 + 16*(t*64+s)`; nothing executes there. A registered type (`sa2v_com_type`: name, method table with slot / argc / name / C function, THISCALL or
  STDCALL, optional IUnknown defaults, optional IID, destroy callback) gets a 64-entry vtable of those addresses in the guest window; an object is 16 guest bytes `[vptr][tag][type][id]` + a host record
  (refcount, host pointer, 4 scratch words). The dispatcher takes `this` from ECX (thiscall: Steam) or the first stack dword (stdcall: DirectInput), reads the method's declared `argc` dwords, checks `this` is
  a live object of that type, calls the C method, writes EAX (and EDX for `SA2V_COMF_RET64`, Steam's `SteamAPICall_t`), pops the return address + the callee-popped dwords. A NULL/unnamed slot, a bad `this` or a
  missing hook TRAPS BY NAME (`ISteamFriends slot 3 (not even named)`). A wrong `argc` would drift the caller's stack: the counts are OpenSA2's, checked there against the image's call sites.
- **Steam.** Getters `SteamApps/User/Utils/Friends/UserStats` return singleton interface objects. `BIsSubscribed`, `BIsSubscribedApp`, `BIsDlcInstalled` (slot 7: HYPOTHESIS for this build) answer true (owned game + Battle DLC);
  `GetSteamID` writes a placeholder id; `GetAppID` returns the id the guest passed to `BIsSubscribedApp` (default 213610); stats/achievements are declined (false, out-params untouched) or recorded; async calls return 0 in EDX:EAX;
  ISteamFriends has no implemented method.
- **Window.** HWND/HICON/HCURSOR are tokens at `0x7e000000/…100000/…200000` (non-zero, outside the guest window). Nothing is sent at creation. Pump as OpenSA2: `PeekMessageW` is the hand-off point (`hooks.block(SLEEP,0)`),
  counts polls, fires injections / the poll budget / the close grace, synthesises `WM_TIMER` only into an empty queue (one outstanding per timer; `SetTimer` proc form calls `TIMERPROC` through `guest_call`), FIFO queue (64) with hwnd and
  message-range filters. `GetMessageW` returns 0 on `WM_QUIT`; on an empty queue it waits for a timer (clock advance / `hooks.block`) or traps by name. `DispatchMessageW`/`SendMessageW` call the window procedure (`SetWindowLongW(GWL_WNDPROC)`
  subclassing works). `DefWindowProcW(WM_CLOSE)` and `DestroyWindow` send `WM_DESTROY`+`WM_NCDESTROY` synchronously. **Quit:** `sa2v_win_request_close(&w)` (PS button via the input module, or the host) posts `WM_CLOSE` to the main window; the
  guest's own handler ends in `PostQuitMessage` -> `WM_QUIT`; if no `WM_QUIT` appears within `close_grace_polls` (120) polls the host posts it. Screen metrics default to 960x544 (configurable); `GetSystemMetrics` answers 0-8, 11-17, 32, 33, 76-80, else traps by name.
  `AdjustWindowRect*` is NOT an import of the image (`sa2v_win_adjust_rect` exists for tests). `MessageBoxA` records and answers the default button (or `msgbox_answer`).
- **Input.** `xinput1_3`: only slot 0 is a pad (`max_pads`), others answer 1167; packet number counts state changes. Vita mapping: cross/circle/square/triangle = A/B/X/Y, d-pad, START/SELECT = START/BACK, L3/R3, **L/R (and L1/R1) = left/right trigger 255**,
  sticks centred with y inverted; LB/RB are free for the rear touch pad (not done). PS button (`sa2v_pad.quit`, rising edge) -> `sa2v_win_request_close`. `dinput8`: `DirectInput8Create` (IID_IDirectInput8A only) -> `IDirectInput8A` (CreateDevice for the keyboard
  and mouse GUIDs, EnumDevices offers NO game controller: the pad comes through XInput, which also skips the image's WMI path) -> `IDirectInputDevice8A` (SetDataFormat 256 / 16|20 bytes, SetCooperativeLevel, Acquire, Unacquire, GetDeviceState, SetProperty, Poll; the rest traps by name).
  Keyboard/mouse state is all zero unless the host sets `in.keys[]` / `in.mouse_*`.
- Not done: rear touch, motors, a real DirectInput controller, SetCursor (not imported), GetDC/BeginPaint family (dialog-only, class L), `XAudio2` behind `CoCreateInstance` (use `sa2v_com_register_class`), the translator glue itself. All Vita parts: compile-checked only, **UNVERIFIED on device**.

## Audio front end (runtime plan step 6, silent)
`sa2v_com_attach(&c, &rt, 0); sa2v_audio_attach(&a, &rt, &c);` registers 5 COM types (IDirectSound8, IDirectSoundBuffer8, IXAudio2, IXAudio2MasteringVoice, IXAudio2SourceVoice), the XAudio2 2.6 class for `CoCreateInstance`, and binds `dsound.dll!Ordinal#11`. Unattached it traps by name. Plain C99, no `__int128`.
- **DirectSound.** `DirectSoundCreate8` always succeeds (CRI's file-system init sits behind it). Buffers live in the guest heap (`Lock` hands back guest pointers, wraps in two pieces); the play cursor is `floor(dt*bytes_per_sec/1e6)` rounded to a block with the remainder carried; write cursor = play + fixed 15 ms lead while playing, = play when stopped; a non-looping buffer stops at its end and reports its last whole block (UNVERIFIED vs real DirectSound); one primary buffer (handed out again); `DuplicateSoundBuffer` shares the store; SetVolume/Pan/Frequency range-checked and forwarded to the backend. Speaker config / caps are invented (HYPOTHESIS).
- **XAudio2.** Format must be PCM or float (no ADPCM/xWMA decoder). Source voices consume on the runtime clock only while started and non-empty (starvation is counted, lost time is not banked); `SamplesPlayed` is 64-bit; frequency ratio in 16.16 fixed point; loops, play ranges, `END_OF_STREAM`. Events OnBufferStart/OnBufferEnd/OnLoopEnd/OnStreamEnd are queued and delivered through `hooks.guest_call` (stdcall, `this` first: HYPOTHESIS, the image passes a NULL callback) on whichever guest thread settles the voice: every voice API call, or `sa2v_audio_pump(&a)`. **The translator/scheduler glue must call `sa2v_audio_pump` periodically** (or sleep until `sa2v_audio_next_event_us`) so callbacks fire without the guest polling; the image polls `GetState` every 10 ms, which already settles. Mastering voice reports 2 channels / 48000 Hz (`a.master_channels/rate`; the game then sets a 6->2 matrix).
- **Backend (`sa2v_audio_backend`).** `open(rate,ch)`, `stream_open/close/play/set(volume,pan,ratio)`, `stream_data(fmt, host ptr, bytes)` = the bytes the clock says were consumed, in order. Null backend (`sa2v_audio_backend_null`) counts them. `sa2v_audio_backend_vita` (`#ifdef __vita__`) is a stub whose `open` fails, so attach falls back to silence.
- **Real mixer needs:** one 48 kHz stereo `sceAudioOut` port + a mixer thread (10-21 ms period) pulling per-stream rings; PCM16/float conversion, 6->2 downmix with the game's matrix, volume/pan, resampling for frequency/ratio; a way to read guest memory off the guest thread (rings filled in `stream_data`, which runs on the guest thread, is the safe choice); `sa2v_audio_pump` from a timer so callbacks do not depend on polling. **UNVERIFIED on device.** COM objects share a pool of 128 and 16 types with Steam/input/d3d9: this uses 5 types and one object per device/buffer/voice.

## D3D9 front end (runtime/d3d9, evidence/runtime-04)
`sa2v_d3d9_attach(&d3, &com, &backend)` (after `sa2v_com_attach`) registers 12 COM types (IDirect3D9, Device, Texture, CubeTexture, VolumeTexture, Surface, VB, IB, VertexDeclaration, VS, PS, ID3DXConstantTable) and binds `Direct3DCreate9` plus 8 `d3dx9_42` imports (HOOK class: trap by name until attached).
COM limits were raised for it: 32 types, 128 slots per type, 4096 objects (`SA2V_COM_*`; thunk range `0x210000..0x220000`).
- **Methods.** Every slot of every table is named with its argument count (from OpenSA2); 71 of the 119 device slots have a handler (all device methods in OpenSA2's M7 list, i.e. everything the game was seen calling), the rest trap by name (fixed function, state blocks, swap chains, queries, UpdateSurface/UpdateTexture/StretchRect/ColorFill, GetRenderTargetData, SetFVF...).
- **Shadow** (`sa2v_gfx_state`): render/sampler states, textures, streams (+freq), indices, decl, VS/PS, RT/DS, viewport, scissor, VS/PS float constants (per-register bit masks), int/bool constants. A setter that changes nothing sets no dirty bit (`stats.sets_redundant`). The backend sees the state and `st->dirty` at each draw/clear; the front end clears it afterwards. `DrawPrimitiveUP` unbinds stream 0 (and indices for the indexed form) like D3D9.
- **Backend** (`sa2v_gfx_backend`): device_create/reset/destroy, begin/end_scene, clear, draw, draw_up, present, resource_create/update/destroy, plus optional observers `on_call`/`on_d3dx`. Resource ids in the state are COM object index + 1. Locks live in the guest heap (lazy, one store per texture chain / buffer); Unlock without D3DLOCK_READONLY calls `resource_update` with the rows or bytes written; D3DX loads call it per level.
- **Backends:** `sa2v_gfx_null_backend` (counters), `sa2v_rec_backend` (stream v1 writer; sinks: memory or FILE*). The stream matches OpenSA2's rule table (generated `sa2v_rec_rules.inc`) except: LockRect honours pRect, FRAME.polls = 0, no NOTE records.
- **d3dx:** DDS (any format named by `sa2v_image_parse`, all levels copied, cube faces), BMP (8/24/32 bpp), TGA (types 1,2,3,9,10,11), 32-bit mip chains box-filtered; PNG = header only (right size, zero pixels, `stats.d3dx_header_only`); JPEG, scaling and format conversion trap by name. CTAB parser + `ID3DXConstantTable` (QI/AddRef/Release, GetConstantByName, GetConstantDesc, SetFloat/Vector/Matrix/Int/Bool into the shadow); native calls none of them before gameplay.
- `cfg.fpu_setup` is the hook the translator glue uses to apply the x87 control word Direct3D 9 sets at CreateDevice (unless D3DCREATE_FPU_PRESERVE).

## The dispatcher (the contract the translator must meet)
`uint32_t sa2v_import_call(void *state, uint8_t *memory, uint32_t slot)`: at the call the guest `ESP` points at the return
address. The dispatcher reads `argc` dwords above it, runs the handler, stores the result in `EAX`, pops the return address
(plus the arguments for stdcall; for cdecl the caller pops them) and returns the return address, which is the guest PC to
continue at. Thunk address of slot `i` = `0x200000 + 16*i` (`sa2v_thunk_addr`, `sa2v_slot_of_thunk`); names found by
`GetProcAddress` (EncodePointer, Fls*, ...) get slots `256+`. Thiscall methods (SteamMetrics) are stdcall rows: `this` stays in ECX.
Not covered by the contract yet: 64-bit returns (none of the 251 need them), `RtlUnwind`/SEH.

Trace: `rt->trace = 1; rt->trace_fn = ...` logs `seq dll!name(args) from caller -> ret`. An unimplemented import (or a guest
fault, or an import that needs a hook that is missing) calls `rt->on_trap` with a message naming it
(`unimplemented import d3d9.dll!Direct3DCreate9 (slot 0, needed=Y) called from 0x...`); production's hook must not return,
the tests' hook does and the dispatcher then returns 0 with state untouched.

## Design decisions
- **No threads in the core.** Blocking operations call `rt->hooks.block/wake` (the single-lock scheduler in `sched/`). With no scheduler a wait that cannot end traps by name, a finite wait advances the virtual clock and times out.
- **Heap in the guest window**, so nothing touches the host `malloc` and the Vita pays only for pages that are used: the arena
  starts as one free block (one header written). Peak/live bytes are counted (`rt->heap`), which feeds the memory budget.
- **Clock is pluggable.** Default virtual clock (deterministic; `clock_tick_us` auto-advances per query), host and Vita clocks in `platform/`.
- **Handles** are small integers (`0x1000 + 4*row`), never guest pointers; module handles and the Steam metrics token live above the window.
- Binding classes: REAL (logic), STUB (constant/no-op answer by design), HOOK (logic that needs a platform hook), TRAP (unbound).

## Done / stubbed / not done (`evidence/runtime-01/coverage.tsv` lists every import)
- 251 imports in the table; 218 argc/conv from OpenSA2's `g_stubs`, 33 from documented Win32 prototypes (no OpenSA2 row).
- Bound (after step 5, `evidence/runtime-03/coverage.tsv`): 91 REAL, 43 STUB, 71 HOOK (platform piece required, 49 of them needed before the title: window/input/Steam attach), 46 TRAP, of which 6 are needed before the title: d3d9 `Direct3DCreate9`, three `d3dx9_42` calls (renderer), dsound `Ordinal#11` (audio), `RaiseException` (deliberate). Earlier, after step 4 (`evidence/runtime-02/coverage.tsv`): 90 REAL, 57 STUB, 23 HOOK, 81 TRAP. The HOOK rows are logic that needs a platform piece and traps by
  name without it: the 6 scheduler/loader hooks (CreateThread, Suspend/ResumeThread, ExitThread need `sa2v_sched`; LoadLibraryA needs `hooks.load_library`,
  EnumSystemLocalesA needs `hooks.guest_call`, both provided by the translator glue) and 17 file imports (need `sa2v_vfs_attach`).
- Trapping and needed before the title (`Y`): after step 5 only 6 remain: d3d9 `Direct3DCreate9` + 3 d3dx9 calls (renderer step), dsound `Ordinal#11` (audio step), `RaiseException` (deliberate trap). user32, xinput, dinput8, `wvsprintfA`, `CoCreateInstance` and the five Steam getters are bound (see above).
- Deliberately simplified: no culture-aware CompareString ordering; GetFullPathNameA does not normalise `..`; FlsFree does not run
  callbacks; GetStdHandle answers NULL (GUI image); registry/ShellExecute/console imports are failing stubs; time zone is UTC.
- Not here: TEB/`fs:` access, SEH/RtlUnwind, the data-DLL loader (`load_library` hook), PE image mapping.

## Build and test
```
tools/timed focused-test "runtime host tests" -- make -C runtime test    # clang + ASan/UBSan + pthreads, 7.9k checks
tools/timed compile "runtime Vita compile" -- make -C runtime vita       # arm-vita-eabi-gcc -c on 22 files, ~24 s
make -C runtime gen                                                       # regenerate the table
```
The Vita check is compile-only: nothing was linked or run on the Vita (UNVERIFIED on device: sceKernel threads/semaphores, FPSCR, sceIo backend).
The check count varies slightly between runs (the real-clock timer test checks every tick it sees).
