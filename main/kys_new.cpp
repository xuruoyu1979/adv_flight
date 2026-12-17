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

void* operator new(size_t n)
{
    void* p = std::malloc(n ? n : 1);
    if (!p) {
        printf("[kys] operator new FAIL n=%u free=%u largest=%u\n", (unsigned)n, (unsigned)kys_heap_free(), (unsigned)kys_heap_largest());
        { esp_log_level_set("*", 3); platform_heap_dump(); }
        std::abort();
    }
    return p;
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, size_t) noexcept { std::free(p); }
void* operator new[](size_t n) { return operator new(n); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete[](void* p, size_t) noexcept { std::free(p); }
