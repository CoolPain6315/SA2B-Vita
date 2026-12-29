int sa2v_qw3;   /* run.cfg qw3= (main.c) / host env SA2V_QW3: bit i = QW_SET[i] native, 0x80000000 = hardware VERIFY (native first with logged stores, rolled back, translated copy kept, compared) */
enum { QW_VERIFY = 0x80000000 };
static uint32_t q3_ent[QW_N], q3_fver[QW_N], q3_fmism[QW_N], q3_fmask[QW_N], q3_fdesync[QW_N];
static uint32_t q3_ver, q3_mism, q3_mfield, q3_first = 0xFFFFFFFFu, q3_first_off, q3_desync, q3_over, q3_nested;
#define Q3_ENT(i) (q3_ent[i]++)
void sa2v_qw3_dump(void (*out)(const char *));
#if !defined(__arm__)
static void q3_out(const char *l);
static uint32_t q3_calls;
#define Q3_COUNT() do { const uint32_t n_ = ++q3_calls; if ((n_ < 128u && n_ % 8u == 0) || (n_ & (n_ - 1u)) == 0 || n_ % 1024u == 0) sa2v_qw3_dump(q3_out); } while (0)   /* (host: small counts show too; the destructor does not run at the harness exit) */
#else
#define Q3_COUNT() ((void)0)
#endif
gfn __remill_function_call;
#define CALLI(tv, ret, d0, d1) do { const uint32_t ti_ = (tv); CALL(__remill_function_call, ti_, ret, d0, d1); } while (0)
#define VCALLI(tv, ret, d0, d1) do { const uint32_t ti_ = (tv); VCALL(__remill_function_call, ti_, ret, d0, d1); } while (0)
/* tail jumps (x86c X86C_TAIL, 0x429070's `jmp 0x41B1F0`): the registers are handed over without a return address (the callee returns to our caller through the
 * one at ESP) and the body ends with the callee's TOP; the verify copy's jump leaving the lifted function (___remill_jump renamed ___remill_q3jp) is replayed */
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
#define VTAILJMP(fn, va) TAILJMP_(fn, va, swr32, q3_call_rec(fn, s, (va), g, 0, 0))
#define VTAILJMPN(fn, va) TAILJMP_(fn, va, swr32, fn(s, (va), g))
/* `jmp reg` (0x426010's COM-method tail jumps): through __remill_jump like the translated code (its copy's jump is replayed) */
#define TAILJMPI(tv) do { const uint32_t ti_ = (tv); TAILJMP_(__remill_jump, ti_, wr32, __remill_jump(s, ti_, g)); } while (0)
#define VTAILJMPI(tv) do { const uint32_t ti_ = (tv); TAILJMP_(__remill_jump, ti_, swr32, q3_call_rec(__remill_jump, s, ti_, g, 0, 0)); } while (0)
