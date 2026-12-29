// C glue for the Razor recorder (razor.cpp). Built only with cmake -DSA2V_RAZOR=ON.
#include "sa2v_razor.h"
#include "razor.h"
#include <cstdio>
#include <cstdlib>
#include <new>

// The C++ runtime razor.cpp needs, without libstdc++/libsupc++ (built -fno-exceptions; see CMakeLists SA2V_RAZOR).
void* operator new(std::size_t n) { void* p = std::malloc(n ? n : 1); if (!p) std::abort(); return p; }
void* operator new[](std::size_t n) { return operator new(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }
namespace std {
[[noreturn]] void __throw_logic_error(const char* m) { std::fprintf(stderr, "razor: logic_error %s\n", m); std::abort(); }
[[noreturn]] void __throw_length_error(const char* m) { std::fprintf(stderr, "razor: length_error %s\n", m); std::abort(); }
[[noreturn]] void __throw_out_of_range_fmt(const char* m, ...) { std::fprintf(stderr, "razor: out_of_range %s\n", m); std::abort(); }
[[noreturn]] void __throw_bad_alloc() { std::abort(); }
[[noreturn]] void __throw_bad_array_new_length() { std::abort(); }
[[noreturn]] void __glibcxx_assert_fail(const char* f, int l, const char* fn, const char* c) noexcept {
  std::fprintf(stderr, "razor: assert %s:%d %s: %s\n", f, l, fn, c); std::abort(); }
}
extern "C" int __cxa_atexit(void (*f)(void*), void* o, void* d);
extern "C" int __aeabi_atexit(void* o, void (*f)(void*), void* d) { return __cxa_atexit(f, o, d); }

extern "C" {
char sa2v_razor_opts[512];
static bool on;

void sa2v_razor_init(void) {
  if (on || !sa2v_razor_opts[0])
    return;
  on = true;
  // the recorder reports on stderr ("razor: <operation> = <status>"); the game has no console, so keep it in a file
  if (std::freopen("ux0:data/sa2v/razor.log", "w", stderr))
    std::setvbuf(stderr, nullptr, _IONBF, 0);
  std::fprintf(stderr, "razor: options %s\n", sa2v_razor_opts);
  razor::initialize(sa2v_razor_opts);
}
void sa2v_razor_frame(void) {
  if (on)
    razor::frame();
}
void sa2v_razor_stop(void) {
  if (on)
    razor::stop();   // writes out a live window still open; razor::terminate() would belong after sceGxmTerminate, which the game never calls
}
void sa2v_razor_register(void *base, size_t bytes) {
  if (on)
    razor::register_buffer(base, bytes);
}
void sa2v_razor_unregister(void *base) {
  if (on)
    razor::unregister_buffer(base);
}
}
