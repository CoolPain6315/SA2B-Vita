#!/usr/bin/env python3
"""gfx_thread_ops.py: turn a recorded `sa2-d3d9-stream/v1` capture (.sa2s) into the compact op stream that
runtime/tests/test_gfx_thread.c reads ("-" = stdin): the device's state setters, draws (with their UP vertex/index
bytes), clears (with rects), scenes, presents, resource creation and unlock uploads, in call order.
Output words are little-endian u32: op, payload word count, payload. Nothing is written to disk when piped:
  python3 -I runtime/tests/gfx_thread_ops.py STREAM.sa2s [--max-frames N] | runtime/build/test_gfx_thread --ops -
"""
import argparse
import mmap
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools" / "census"))
import stream_draws as sd  # noqa: E402

(RS, SS, TEX, STREAM, FREQ, VSF, PSF, VSI, PSI, VSB, PSB, VP, SCISSOR, RT, DS, DECL, VS, PS, IND, DRAW, DRAWI, DRAWUP,
 DRAWIUP, CLEAR, PRESENT, BEGIN, END, CREATE, UPDATE) = range(1, 30)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("stream", type=Path)
    ap.add_argument("--max-frames", type=int, default=None)
    a = ap.parse_args()
    out = sys.stdout.buffer
    ids = {0: 0}

    def oid(addr):
        if addr not in ids:
            ids[addr] = len(ids)
        return ids[addr]

    chunks = []
    nbytes = [0]

    def emit(op, words=(), data=b""):
        pad = (-len(data)) % 4
        chunks.append(struct.pack("<II%dI" % len(words), op, len(words) + (len(data) + pad) // 4, *words) + bytes(data) + b"\0" * pad)
        if len(chunks) >= 4096:
            flush()

    def flush():
        b = b"".join(chunks)
        chunks.clear()
        nbytes[0] += len(b)
        out.write(b)

    with open(a.stream, "rb") as f:
        mm = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)
        buf = memoryview(mm)
        header, hb, _ver = sd.read_header(buf)
        names = {(t, s): n for t, s, n, _ in header["methods"]}
        frames = 0
        for kind, _seq, p, end in sd.iter_records(buf, hb):
            if kind == -1:
                break
            if kind == sd.KIND_FRAME:
                frames += 1
                if a.max_frames is not None and frames >= a.max_frames:
                    break
                continue
            if kind != sd.KIND_CALL:
                continue
            typ, slot, this, _thread, argc = struct.unpack_from("<HHIII", buf, p)
            q = p + 16
            g = struct.unpack_from("<%dI" % argc, buf, q)
            q += 4 * argc
            _eax, nblobs = struct.unpack_from("<II", buf, q)
            q += 8
            blobs = sd.parse_blobs(buf, q, end, nblobs) if nblobs else []
            n = names.get((typ, slot), "")

            def blob(role, arg=None):
                for r, ar, d in blobs:
                    if r == role and (arg is None or ar == arg):
                        return bytes(d)
                return None

            if typ == 1:
                if n == "SetRenderState":
                    emit(RS, (g[0], g[1]))
                elif n == "SetSamplerState":
                    emit(SS, (g[0], g[1], g[2]))
                elif n == "SetTexture":
                    emit(TEX, (g[0], oid(g[1])))
                elif n == "SetStreamSource":
                    emit(STREAM, (g[0], oid(g[1]), g[2], g[3]))
                elif n == "SetStreamSourceFreq":
                    emit(FREQ, (g[0], g[1]))
                elif n in ("SetVertexShaderConstantF", "SetPixelShaderConstantF", "SetVertexShaderConstantI",
                           "SetPixelShaderConstantI", "SetVertexShaderConstantB", "SetPixelShaderConstantB"):
                    d = blob(sd.BLOB_IN, 1)
                    if d is not None:
                        op = {"SetVertexShaderConstantF": VSF, "SetPixelShaderConstantF": PSF, "SetVertexShaderConstantI": VSI,
                              "SetPixelShaderConstantI": PSI, "SetVertexShaderConstantB": VSB, "SetPixelShaderConstantB": PSB}[n]
                        emit(op, (g[0], g[2]), d)
                elif n == "SetViewport":
                    d = blob(sd.BLOB_IN, 0)
                    if d is not None and len(d) >= 24:
                        emit(VP, (), d[:24])
                elif n == "SetScissorRect":
                    d = blob(sd.BLOB_IN, 0)
                    if d is not None and len(d) >= 16:
                        emit(SCISSOR, (), d[:16])
                elif n == "SetRenderTarget":
                    emit(RT, (g[0], oid(g[1])))
                elif n == "SetDepthStencilSurface":
                    emit(DS, (oid(g[0]),))
                elif n == "SetVertexDeclaration":
                    emit(DECL, (oid(g[0]),))
                elif n == "SetVertexShader":
                    emit(VS, (oid(g[0]),))
                elif n == "SetPixelShader":
                    emit(PS, (oid(g[0]),))
                elif n == "SetIndices":
                    emit(IND, (oid(g[0]),))
                elif n == "DrawPrimitive":
                    emit(DRAW, (g[0], g[1], g[2]))
                elif n == "DrawIndexedPrimitive":
                    emit(DRAWI, tuple(g[:6]))
                elif n == "DrawPrimitiveUP":
                    d = blob(sd.BLOB_IN, 2) or b""
                    emit(DRAWUP, (g[0], g[1], g[3], len(d)), d)
                elif n == "DrawIndexedPrimitiveUP":
                    ix = blob(sd.BLOB_IN, 4) or b""
                    v = blob(sd.BLOB_IN, 6) or b""
                    pad = (-len(v)) % 4
                    emit(DRAWIUP, (g[0], g[1], g[2], g[3], g[5], g[7], len(v), len(ix)), v + b"\0" * pad + ix)
                elif n == "Clear":
                    d = blob(sd.BLOB_IN, 1) or b""
                    emit(CLEAR, (g[0], g[2], g[3], g[4], g[5], len(d)), d)
                elif n == "Present":
                    emit(PRESENT)
                elif n == "BeginScene":
                    emit(BEGIN)
                elif n == "EndScene":
                    emit(END)
                elif n in ("CreateTexture", "CreateVertexBuffer", "CreateIndexBuffer", "CreateVertexShader", "CreatePixelShader",
                           "CreateVertexDeclaration", "CreateRenderTarget", "CreateDepthStencilSurface", "CreateCubeTexture"):
                    outarg = {"CreateTexture": 6, "CreateVertexBuffer": 4, "CreateIndexBuffer": 4, "CreateVertexShader": 1,
                              "CreatePixelShader": 1, "CreateVertexDeclaration": 1, "CreateRenderTarget": 6,
                              "CreateDepthStencilSurface": 6, "CreateCubeTexture": 5}[n]
                    o = blob(sd.BLOB_OUT, outarg)
                    if o is not None and len(o) >= 4:
                        code = blob(sd.BLOB_IN, 0) if n in ("CreateVertexShader", "CreatePixelShader", "CreateVertexDeclaration") else None
                        kindv = {"CreateTexture": 1, "CreateCubeTexture": 2, "CreateVertexBuffer": 5, "CreateIndexBuffer": 6,
                                 "CreateVertexDeclaration": 7, "CreateVertexShader": 8, "CreatePixelShader": 9}.get(n, 4)
                        emit(CREATE, (oid(struct.unpack_from("<I", o, 0)[0]), kindv, g[0], g[1] if argc > 1 else 0, len(code or b"")), code or b"")
            elif n in ("UnlockRect", "Unlock") and typ in (2, 5, 7, 8):
                d = blob(sd.BLOB_LOCKED)
                if d is not None:
                    emit(UPDATE, (oid(this), len(d)), d)
        flush()
        try:
            buf.release()
            mm.close()
        except BufferError:
            pass
    sys.stderr.write("gfx_thread_ops: %d frames, %d objects, %.1f MB of ops\n" % (frames, len(ids), nbytes[0] / 1048576.0))


if __name__ == "__main__":
    main()
