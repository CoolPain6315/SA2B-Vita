# Building SA2B-Vita from Source

This guide explains how to reproduce the static translation pipeline and compile `eboot.bin` / `sa2v_game.vpk` for PlayStation Vita from your own legal Steam copy of *Sonic Adventure 2* (`sonic2app.exe`).

---

## Prerequisites

1. **Your own Steam copy of *Sonic Adventure 2***
   - Provide an unpacked copy of your Steam `sonic2app.exe` at:
     ```
     game-files/steam/sonic2app.exe.unpacked.exe
     ```
   - *(Note: The Steam executable is wrapped with SteamStub DRM; it must be unpacked locally before static lifting so the `.text` code section is readable.)*
2. **Docker** (x86_64 or Rosetta/QEMU emulation) for **Remill 5.0.7** (`remill-lift-14`, `remill-clang-14`, `remill-llvm-link-14`).
3. **Remill 5.0.7 package & source** (pinned commit `c0f90b9e4a251615288ed4b65ead81cea617da8c`):
   - `tools-ext/remill/remill-5.0.7.c0f90b9-x86_64.deb` (from the [Remill releases](https://github.com/lifting-bits/remill/releases))
   - `tools-ext/remill-src/remill-c0f90b9e4a251615288ed4b65ead81cea617da8c/` (matching Remill source tarball)
4. **LLVM / Clang** (`clang` with ARMv7/Thumb2 target support, tested with LLVM 14–18).
5. **VitaSDK** installed at `/usr/local/vitasdk` (or set `$VITASDK`), with `arm-vita-eabi-gcc`, `arm-vita-eabi-ar`, `arm-vita-eabi-objcopy`, `vita-pack-vpk`, and `cmake` (>= 3.16).
6. **Python 3** (`python3`).

---

## Step 1 — Build the Remill Docker Image

Build the `sa2v-remill` container image using the included Dockerfile:

```bash
docker build -t sa2v-remill -f tools/docker/remill/Dockerfile tools-ext/remill
```

---

## Step 2 — Build the Custom x86 / x87 Semantics Bitcode

SA2B-Vita uses custom x87 precision-control semantics (`tools/x87sem/gen/X87_sa2v.cpp` + `tools/x87sem/semantics_extra.cpp`) built on top of Remill 5.0.7:

```bash
tools/x87sem/build_semantics.sh build/x87sem/sa2v tools/x87sem/gen/X87_sa2v.cpp
```

This produces `build/x87sem/sa2v/x86.bc`.

For the default `fx` layout (`SA2V_X87_LAYOUT=fx` / `-DSA2V_X87_FX=ON`), the precomputed offset header is already included at `tools/x87sem/x87fx/offsets_vita.h`. To regenerate target `State` struct offsets from a register probe IR, run:

```bash
python3 tools/x87sem/gen_offsets.py <probe.opt.ll> build/x87sem/offsets_vita.h VITA
```

---

## Step 3 — Lift & Translate `sonic2app.exe` to ARMv7/Thumb2

### 3.1 Seed Function Map
The lifter reads a JSON list of function entry virtual addresses (`{"functions": [{"address": "0x..."}, ...]}`), generated locally from your `sonic2app.exe` (for example using Ghidra or OpenSA2's analyzer) and placed at:

```
research/OpenSA2/private/map-run-seedfinal/private/generated/function-map.json
```

*(or update `MAP=` in `tools/x87sem/glue/translate_all.sh` to point to your generated map).*

### 3.2 Run Whole-Program Lifting & Post-Lift IR Pipeline

Start a persistent Remill container to speed up lifting, then lift all functions and compile them for Vita (`thumbv7a-none-eabihf`, Cortex-A9 + NEON):

```bash
# Optional: keep a persistent lifting container running
tools/x87sem/lift_server.sh start build/x87sem/sa2v

# Lift functions and discover transitive direct callees
tools/x87sem/glue/translate_all.sh build/translate-all 4

# Compile lifted IR (.sa2v.ll) to Vita ARMv7/Thumb2 object files in batches
# Set SA2V_X87_LAYOUT=fx to use the 8-byte-aligned FXSAVE x87 slot layout
SA2V_X87_LAYOUT=fx tools/x87sem/glue/build_batch.sh vita build/translate-all/all.txt 8 20
```

Each lifted module passes through `tools/x87sem/pipeline.sh` / `pipeline_batch.py`:
1. Preemption check insertion (`tools/x87sem/preempt.py`)
2. Custom x87 pre-pass (`tools/x87sem/prepass.py`)
3. 80-bit `x86_fp80` to IEEE-754 `double` lowering (`tools/x87sem/f80_double_sa2v.py`, based on `research/OpenSA2/tools/s8/f80_double.py`)
4. Optional `fx` x87 slot alignment (`tools/x87sem/x87_layout.py`)
5. Vita IR cleanup & Remill hook exposure (`tools/vita_ir_cleanup.py`)
6. Empty-x87-stack versioning & local flag elimination (`tools/x87sem/top0_version.py`, `tools/x87sem/flags_local.py`)
7. Two-pass `clang -O2 -target thumbv7a-none-eabihf -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard`

### 3.3 Archive Lifted Objects & Generate Dispatch Table

Build `libsa2v_lifted.a`, `libsa2v_hot.a`, and `table.c`:

```bash
# Pass SA2V_X87_LAYOUT=fx if built with the fx layout above
SA2V_X87_LAYOUT=fx tools/x87sem/glue/link_all.sh vita build/link-all-vita
```

Generate the renamed object wrappers used by native hooks (`tools/vita_fsk_obj.sh`, `tools/vita_p2_obj.sh`):

```bash
tools/vita_fsk_obj.sh
tools/vita_p2_obj.sh
```

---

## Step 4 — Build `eboot.bin` and the VPK with VitaSDK & CMake

Configure and build `poc/sa2v-vita`:

```bash
export VITASDK=/usr/local/vitasdk
export PATH="$VITASDK/bin:$PATH"

cmake -S poc/sa2v-vita -B build/vita-release \
  -DCMAKE_TOOLCHAIN_FILE="$VITASDK/share/vita.toolchain.cmake" \
  -DSA2V_LINK_DIR=build/link-all-vita \
  -DSA2V_VITA_OBJROOT=build/sa2v-vita \
  -DSA2V_X87_FX=ON \
  -DSA2V_EXTENDED_MEMORY=ON \
  -DSA2V_MOVIE_NATIVE=ON

cmake --build build/vita-release -j"$(nproc 2>/dev/null || sysctl -n hw.ncpu)"
```

This builds `build/vita-release/eboot.bin` and packages `build/vita-release/sa2v_game.vpk`.

> **Note on `SA2V_X87_FX`:** If you built the lifted objects without `SA2V_X87_LAYOUT=fx`, configure CMake with `-DSA2V_X87_FX=OFF`. Both `SA2V_LINK_DIR` and `SA2V_VITA_OBJROOT` must match the same layout (indicated by the `X87_LAYOUT_FX` marker file).

---

## Step 5 — Build the Vita Data Folder

Use the cross-platform builder in `builder/` (or the release builder archive) with your Steam *Sonic Adventure 2* installation to generate the `ux0:data/sa2v/` folder, copy it to your PS Vita, and install the compiled `.vpk` via VitaShell.

## Optional French interface

For a French build, add `-DSA2V_UI_FR=ON` to the CMake invocation in step 4.
Pass `--french` to `tools/sa2v_builder.py` on a fresh install so that the
generated UserConfig.cfg also selects French text (language 3). Update mode
leaves existing configurations alone. Neither switch changes the voice track.

The C switch covers native settings text, Chao World help and prize labels.
The settings font atlas supports printable ASCII. Some headings, prompts and
LiveArea elements are baked into art and require separately localized assets.
This repository does not distribute game textures or a mod pack.

Run the language tests from the repository root with a host C compiler and Python 3.

```sh
for lang in 0 1; do
    cc -std=gnu99 -DSA2V_UI_FR=$lang -Iruntime/native \
        runtime/tests/test_ui_language.c runtime/native/sa2v_optscreen.c \
        runtime/native/sa2v_options.c runtime/native/sa2v_optpack.c \
        runtime/native/sa2v_font_data.c -lm -o /tmp/sa2v-ui-test || exit 1
    /tmp/sa2v-ui-test || exit 1
done
python3 tools/test_sa2v_builder_language.py
```
