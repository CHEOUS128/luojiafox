#include "heap_pool.h"
#include "heap_allocator.h"
#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

unsigned long test_interrupt_mask;

static void check_default_pool(void)
{
    assert(heap_get_free() == 0);
    assert(!heap_malloc(0));
    const uint32_t capacity = heap_get_free();
    assert(capacity == 60u * 1024u - 8u);
    assert(!heap_malloc(UINT32_MAX));
    test_interrupt_mask = 1;
    void *a = heap_malloc(1);
    assert(a && heap_get_free() == capacity - 16 && test_interrupt_mask == 1);
    test_interrupt_mask = 0;
    heap_free(a);
    heap_free(NULL);
    assert(!test_interrupt_mask && heap_get_free() == capacity);
    assert(heap_get_ever_free() == capacity - 16);
}

static void check_isolation(void)
{
    _Alignas(8) uint8_t a[128], b[160];
    heap_pool_t x = {0}, y = {0};
    assert(!heap_pool_alloc(&x, 8));
    assert(!heap_pool_init(&x, a, 23));
    assert(heap_pool_init(&x, a + 1, sizeof(a) - 1));
    assert(heap_pool_init(&y, b, sizeof(b)));
    assert(x.capacity == 112 && y.capacity == 152);
    uint8_t *item = heap_pool_alloc(&x, 16);
    assert(item && (uintptr_t)item % 8 == 0);
    assert(!heap_pool_init(&x, NULL, 64));
    assert(!heap_pool_release(&y, item));
    assert(!heap_pool_release(&x, item + 1));
    assert(!heap_pool_release(&x, NULL));
    assert(heap_pool_release(&x, item));
    assert(!heap_pool_release(&x, item));
    assert(y.free_bytes == y.capacity && y.minimum_free_bytes == y.capacity);
    assert(x.minimum_free_bytes == x.capacity - 24);
    assert(heap_pool_init(&x, a, sizeof(a)));
    assert(x.free_bytes == x.capacity && x.minimum_free_bytes == x.capacity);
}

static void check_coalescing(void)
{
    _Alignas(8) uint8_t storage[264];
    heap_pool_t pool;
    assert(heap_pool_init(&pool, storage, sizeof(storage)));
    void *a = heap_pool_alloc(&pool, 56);
    void *b = heap_pool_alloc(&pool, 56);
    void *c = heap_pool_alloc(&pool, 56);
    void *d = heap_pool_alloc(&pool, 56);
    assert(a && b && c && d && !pool.free_bytes);
    assert(heap_pool_release(&pool, a));
    assert(heap_pool_release(&pool, c));
    assert(!heap_pool_alloc(&pool, 72));
    assert(heap_pool_release(&pool, b));
    assert(!heap_pool_release(&pool, b));
    void *joined = heap_pool_alloc(&pool, 184);
    assert(joined == a);
    assert(heap_pool_release(&pool, d));
    assert(heap_pool_release(&pool, joined));
    assert(pool.free_bytes == pool.capacity && pool.minimum_free_bytes == 0);
    assert(heap_pool_alloc(&pool, 232) == a);
    assert(pool.free_bytes == 0); /* 16 字节尾部并入当前块。 */
}

static void check_many_allocations(void)
{
    _Alignas(8) uint8_t storage[2048];
    heap_pool_t pool;
    assert(heap_pool_init(&pool, storage, sizeof(storage)));
    uint8_t *slots[32] = {0};
    uint32_t lengths[32] = {0};
    uint32_t seed = 7;
    for (unsigned int step = 0; step < 10000; ++step)
    {
        seed = seed * 1664525u + 1013904223u;
        uint32_t i = seed >> 27;
        uint32_t prior_minimum = pool.minimum_free_bytes;
        if (slots[i])
        {
            for (uint32_t j = 0; j < lengths[i]; ++j)
                assert(slots[i][j] == i + 1);
            assert(heap_pool_release(&pool, slots[i]));
            slots[i] = NULL;
        }
        else
        {
            lengths[i] = 1u + seed % 201u;
            slots[i] = heap_pool_alloc(&pool, lengths[i]);
            if (slots[i])
            {
                assert((uintptr_t)slots[i] % 8 == 0);
                memset(slots[i], i + 1, lengths[i]);
            }
        }
        assert(pool.minimum_free_bytes <= prior_minimum && pool.minimum_free_bytes <= pool.free_bytes);
        assert(pool.free_bytes <= pool.capacity);
    }
    for (unsigned int i = 0; i < 32; ++i)
        if (slots[i])
            assert(heap_pool_release(&pool, slots[i]));
    assert(pool.free_bytes == pool.capacity);
    assert(heap_pool_alloc(&pool, pool.capacity - 8) != NULL);
}

int main(void)
{
    check_default_pool();
    check_isolation();
    check_coalescing();
    check_many_allocations();
    puts("PASS: isolated pools, alignment, fragmentation, merging, 10000 operations and lock restoration");
    return 0;
}
