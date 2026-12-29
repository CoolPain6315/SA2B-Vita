# emit.py VA BODY.c DESCRIPTION-FILE COUNTER-INDEX -> a C native for sa2v_native_ninja2.c on stdout
import sys
va = sys.argv[1].lower(); body = open(sys.argv[2]).read(); desc = open(sys.argv[3]).read().rstrip(); idx = sys.argv[4]
body = "\n".join("    " + l for l in body.split("\n"))
print('''
%s
static inline __attribute__((always_inline)) void body_%s(u8 *s, u8 *g, const uint32_t SELF, const int p24) {
    X86C_PROLOGUE
%s
out:
    X86C_EPILOGUE
}
static __attribute__((noinline, cold)) void body_%s_pc53(u8 *s, u8 *g, const uint32_t SELF) { body_%s(s, g, SELF, 0); }
void *sub_%s(void *state, uint32_t pc, void *memory) {
    (void)pc;
    const uint32_t SELF = 0x%sU; MARK(SELF);
    u8 *s = (u8 *)state, *g = (u8 *)memory;
    if (__builtin_expect(pc24(s), 1)) body_%s(s, g, SELF, 1); else body_%s_pc53(s, g, SELF);
    sa2v_native_ninja2_calls6[%s]++;
    return memory;
}''' % (desc, va, body, va, va, va, va.upper(), va, va, idx))
