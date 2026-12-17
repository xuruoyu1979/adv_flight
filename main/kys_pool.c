// Small first-fit pool for image payloads / texture planes (avoids heap
// fragmentation on the PSRAM-less ESP32-S3).
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>

typedef struct Block { size_t size; struct Block* next; } Block;
static uint8_t* pool_mem = NULL;
static size_t pool_total = 0;
static Block* freelist = NULL;
static int inited = 0;

void kys_pool_init(size_t bytes)
{
    if (inited) return;
    inited = 1;
    uint8_t* p = (uint8_t*)malloc(bytes);
    if (!p) { printf("[kys] pool init failed (%u)\n", (unsigned)bytes); return; }
    pool_mem = p;
    pool_total = bytes;
    freelist = (Block*)p;
    freelist->size = bytes - sizeof(Block);
    freelist->next = NULL;
}

void kys_pool_info(size_t* total, size_t* largest)
{
    size_t lg = 0;
    for (Block* b = freelist; b; b = b->next) if (b->size > lg) lg = b->size;
    if (total) *total = pool_total;
    if (largest) *largest = lg;
}

static inline size_t align16(size_t n) { return (n + 15u) & ~(size_t)15u; }

void* kys_alloc(size_t n)
{
    if (!pool_mem) return malloc(n);
    if (n == 0) return NULL;
    n = align16(n);
    Block** prev = &freelist;
    for (Block* b = freelist; b; prev = &b->next, b = b->next) {
        if (b->size >= n) {
            if (b->size >= n + sizeof(Block) + 16) {
                Block* nb = (Block*)((uint8_t*)b + sizeof(Block) + n);
                nb->size = b->size - n - sizeof(Block);
                nb->next = b->next;
                *prev = nb;
                b->size = n;
            } else {
                *prev = b->next;
            }
            return (uint8_t*)b + sizeof(Block);
        }
    }
    return NULL;
}

void kys_free(void* p)
{
    if (!p) return;
    if (!pool_mem) { free(p); return; }
    if ((uint8_t*)p < pool_mem + sizeof(Block) || (uint8_t*)p >= pool_mem + pool_total) { free(p); return; }
    Block* b = (Block*)((uint8_t*)p - sizeof(Block));
    // insert sorted by address and coalesce
    Block** pp = &freelist;
    while (*pp && *pp < b) pp = &(*pp)->next;
    b->next = *pp;
    *pp = b;
    // coalesce with next
    if (b->next && (uint8_t*)b + sizeof(Block) + b->size == (uint8_t*)b->next) {
        b->size += sizeof(Block) + b->next->size;
        b->next = b->next->next;
    }
    // coalesce with prev: walk to find prev
    Block* cur = freelist; Block* prev = NULL;
    while (cur && cur != b) { prev = cur; cur = cur->next; }
    if (prev && (uint8_t*)prev + sizeof(Block) + prev->size == (uint8_t*)b) {
        prev->size += sizeof(Block) + b->size;
        prev->next = b->next;
    }
}
