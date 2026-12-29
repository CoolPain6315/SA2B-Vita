/* Host harness: run a translated SA2 function through the translator glue with the real runtime (imports bound,
 * IAT patched), translating callees on demand (see boot.sh). Prints the result registers and a trap message.
 * Usage: test_glue EXE ENTRY_VA [EBX ECX EDX ESI EDI as hex, optional]   (exit 0 = returned, 3 = trap) */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include "sa2v_glue.h"
#include "sa2v_window.h"
#include "sa2v_com.h"
#include "sa2v_input.h"
#include "sa2v_vfs.h"
#include "sa2v_d3d9.h"
#include "sa2v_audio.h"
#include <signal.h>
#include <unistd.h>

static sa2v_rec g_rec; static FILE *g_rec_file;
static void stop_run(int sig) {     /* time limit: close the D3D9 recording cleanly and report */
    (void)sig;
    if (g_rec_file) { sa2v_rec_end(&g_rec); fclose(g_rec_file); }
    printf("TIME LIMIT reached; frames presented %u, D3D9 calls %u\n", g_rec.frames, g_rec.calls);
    fflush(stdout);
    _exit(0);
}

static void trace_cb(void *c, const char *l) { (void)c; printf("T %s\n", l); }
extern const sa2v_glue_fn sa2v_glue_table[];
extern const unsigned sa2v_glue_table_n;

static uint32_t u32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static uint16_t u16(const uint8_t *p) { uint16_t v; memcpy(&v, p, 2); return v; }

void sa2v_glue_fatal(const char *msg) {          /* overrides the weak default: a trap ends the run with exit 3 */
    printf("TRAP %s\n", msg);
    fflush(stdout);
    exit(3);
}

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: test_glue EXE ENTRY_VA [EBX ECX EDX ESI EDI]\n"); return 2; }
    uint8_t *mem = mmap(NULL, 0x10000000u, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (mem == MAP_FAILED) { perror("mmap"); return 2; }
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror(argv[1]); return 2; }
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *pe = malloc(n);
    if (fread(pe, 1, n, f) != (size_t)n) return 2;
    fclose(f);
    uint32_t lfanew = u32(pe + 0x3C), nsec = u16(pe + lfanew + 6), optsz = u16(pe + lfanew + 20);
    memcpy(mem + 0x400000, pe, u32(pe + lfanew + 24 + 60));
    const uint8_t *s = pe + lfanew + 24 + optsz;
    for (uint32_t i = 0; i < nsec; i++, s += 40) {
        uint32_t vsize = u32(s + 8), va = u32(s + 12), raw = u32(s + 16), rawptr = u32(s + 20);
        memcpy(mem + 0x400000 + va, pe + rawptr, raw < vsize || !vsize ? raw : vsize);
    }
    extern uint8_t *g_guest; g_guest = mem;
    static sa2v_rt rt;
    sa2v_rt_init_default(&rt, mem);
    rt.trace = 1; rt.trace_fn = trace_cb;
    sa2v_coverage cov = sa2v_imports_bind();
    sa2v_glue_init(&rt, mem, sa2v_glue_table, sa2v_glue_table_n);
    sa2v_glue_install_hooks(&rt);
    /* the runtime's modules: window/message model, COM thunks + Steam, input, file system (game root = the
     * user's Steam copy, read-only; saves under build/) */
    static sa2v_win win; sa2v_win_attach(&win, &rt);
    static sa2v_com com; sa2v_com_attach(&com, &rt, 0);
    static sa2v_steam steam; sa2v_steam_attach(&steam, &com);
    static sa2v_input in; sa2v_input_attach(&in, &rt, &com);
    static sa2v_vfs vfs;
    const char *game_root = getenv("SA2V_GAME_ROOT") ? getenv("SA2V_GAME_ROOT") : "/Users/jamal/SA2-Steam";
    sa2v_vfs_init(&vfs, &sa2v_fsb_posix, "C:\\SA2", game_root, "build/glue-saves");
    sa2v_vfs_attach(&vfs, &rt);
    static sa2v_audio audio; sa2v_audio_attach(&audio, &rt, &com);          /* silent (null backend) */
    static sa2v_d3d9 d3d;
    g_rec_file = fopen(getenv("SA2V_REC") ? getenv("SA2V_REC") : "build/glue-boot.sa2s", "wb");
    sa2v_rec_init(&g_rec, sa2v_rec_file_sink, g_rec_file);
    static sa2v_gfx_backend recbe; recbe = sa2v_rec_backend(&g_rec, &d3d);
    sa2v_d3d9_attach(&d3d, &com, &recbe);
    signal(SIGALRM, stop_run);
    alarm(getenv("SA2V_MAX_SECONDS") ? (unsigned)atoi(getenv("SA2V_MAX_SECONDS")) : 60);
    unsigned unmatched = 0, patched = sa2v_glue_patch_iat(0x400000, &unmatched);
    printf("imports bound real %u stub %u hook %u trap %u; IAT entries patched %u (unmatched %u); %u translated functions\n",
           cov.real, cov.stub, cov.hook, cov.trap, patched, unmatched, sa2v_glue_table_n);

    static uint8_t state[SA2V_GLUE_STATE_BYTES] __attribute__((aligned(16)));
    uint16_t cw = 0x027F;
    memcpy(state + HOST_FPU_CW, &cw, 2);
    uint32_t esp = SA2V_MAIN_STACK_BASE + 0x100000u - 64;
    memcpy(state + HOST_ESP, &esp, 4);
    const int offs[5] = {HOST_EBX, HOST_ECX, HOST_EDX, HOST_ESI, HOST_EDI};
    for (int i = 0; i < 5 && 3 + i < argc; i++) { uint32_t v = (uint32_t)strtoul(argv[3 + i], NULL, 16); memcpy(state + offs[i], &v, 4); }
    sa2v_glue_set_main_state(state);
    rt.state = state;
    uint32_t entry = strcmp(argv[2], "pe") == 0 ? 0x400000u + u32(pe + lfanew + 40) : (uint32_t)strtoul(argv[2], NULL, 16);
    printf("entry 0x%08x\n", entry);
    uint32_t eax = sa2v_glue_call_on(state, entry, 0, NULL);
    const sa2v_glue *g = sa2v_glue_stats();
    printf("RETURNED eax=%08x; lifted calls %llu, runtime thunk calls %llu\n", eax, g->lifted_calls, g->thunk_calls);
    return 0;
}
