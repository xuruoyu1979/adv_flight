// adv_kys: global operator new that reports allocation failures before throwing.
#include <new>
#include <cstdlib>
#include <cstdio>
#include <cstdint>

extern "C" {
uint32_t kys_heap_free(void);
uint32_t kys_heap_largest(void);
void platform_heap_dump(void);
void esp_log_level_set(const char*, int);
}

static void dump_stack_ret(void) __attribute__((unused));
static void dump_stack_ret(void)
{
    uint32_t sp;
    __asm__ volatile("mov %0, sp" : "=r"(sp));
    const uint32_t* p = (const uint32_t*)sp;
    int shown = 0;
    printf(" stack:");
    for (int i = 0; i < 160 && shown < 8; i++) {
        uint32_t v = p[i];
        if ((v >= 0x42000000u && v < 0x42400000u) && ((v & 3u) == 0u)) {
            // print candidate code pointers; they may include data, but callers near code look like text addresses
            printf(" %lx", (unsigned long)v);
            shown++;
        }
    }
    printf("\n");
}

void* operator new(size_t n)
{
    void* p = std::malloc(n ? n : 1);
    if (!p) {
        printf("[kys] operator new FAIL n=%u free=%u largest=%u\n", (unsigned)n, (unsigned)kys_heap_free(), (unsigned)kys_heap_largest());
        dump_stack_ret();
        std::abort();
    }
    return p;
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, size_t) noexcept { std::free(p); }
void* operator new[](size_t n) { return operator new(n); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete[](void* p, size_t) noexcept { std::free(p); }
