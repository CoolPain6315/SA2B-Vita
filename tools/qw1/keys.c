int sa2v_qw1;   /* run.cfg qw1= (main.c) / host env SA2V_QW1: bit i = QW_SET[i] native, 0x80000000 = hardware VERIFY (native first with logged stores, rolled back, translated copy kept, compared) */
enum { QW_VERIFY = 0x80000000 };
static uint32_t qv_ent[QW_N], qv_fver[QW_N], qv_fmism[QW_N], qv_fmask[QW_N], qv_fdesync[QW_N];
static uint32_t qv_ver, qv_mism, qv_mfield, qv_first = 0xFFFFFFFFu, qv_first_off, qv_desync, qv_over, qv_nested;
#define QV_ENT(i) (qv_ent[i]++)
void sa2v_qw1_dump(void (*out)(const char *));
#if !defined(__arm__)
static void qv_out(const char *l);
static uint32_t qv_calls;
#define QV_COUNT() do { if (++qv_calls % 4096u == 0) sa2v_qw1_dump(qv_out); } while (0)
#else
#define QV_COUNT() ((void)0)
#endif
gfn __remill_function_call;
#define CALLI(tv, ret, d0, d1) do { const uint32_t ti_ = (tv); CALL(__remill_function_call, ti_, ret, d0, d1); } while (0)
#define VCALLI(tv, ret, d0, d1) do { const uint32_t ti_ = (tv); VCALL(__remill_function_call, ti_, ret, d0, d1); } while (0)
/* tail jumps (x86c X86C_TAIL, 0x429070's `jmp 0x41B1F0`): the registers are handed over without a return address (the callee returns to our caller through the
 * one at ESP) and the body ends with the callee's TOP; the verify copy's jump leaving the lifted function (___remill_jump renamed ___remill_qwjp) is replayed */
gfn __remill_jump;
#define TAILJMP_(fn, va, W, how) do { \
        { const uint16_t sw_ = (uint16_t)(swbase | (top0 << 11)); memcpy(s + N_SW, &sw_, 2); } \
        W(s + N_EAX, eax); W(s + N_ECX, ecx); W(s + N_EDX, edx); W(s + N_EBX, ebx); \
        W(s + N_EBP, ebp); W(s + N_ESI, esi); W(s + N_EDI, edi); W(s + N_ESP, esp); \
        how; MARK(SELF); \
        eax = rd32(s + N_EAX); ecx = rd32(s + N_ECX); edx = rd32(s + N_EDX); ebx = rd32(s + N_EBX); \
        ebp = rd32(s + N_EBP); esi = rd32(s + N_ESI); edi = rd32(s + N_EDI); esp = rd32(s + N_ESP); \
        { uint16_t sw_; memcpy(&sw_, s + N_SW, 2); swbase = sw_ & ~0x3800u; top_out = ((unsigned)sw_ >> 11) & 7u; } \
    } while (0)
#define TAILJMP(fn, va) TAILJMP_(fn, va, wr32, fn(s, (va), g))
#define VTAILJMP(fn, va) TAILJMP_(fn, va, swr32, qv_call_rec(fn, s, (va), g, 0, 0))
#define VTAILJMPN(fn, va) TAILJMP_(fn, va, swr32, fn(s, (va), g))
/* `jmp reg` (0x426010's COM-method tail jumps): through __remill_jump like the translated code (its copy's jump is replayed) */
#define TAILJMPI(tv) do { const uint32_t ti_ = (tv); TAILJMP_(__remill_jump, ti_, wr32, __remill_jump(s, ti_, g)); } while (0)
#define VTAILJMPI(tv) do { const uint32_t ti_ = (tv); TAILJMP_(__remill_jump, ti_, swr32, qv_call_rec(__remill_jump, s, ti_, g, 0, 0)); } while (0)
