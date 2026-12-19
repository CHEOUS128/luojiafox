#ifndef HEAP_POOL_H
#define HEAP_POOL_H

#include <stdbool.h>
#include <stdint.h>

/* 存储由调用方持有。不同池互不共享状态，同一池的并发访问由外层串行化。 */
typedef struct
{
    uint8_t *storage;
    uint32_t capacity;
    uint32_t first_free;
    uint32_t free_bytes;
    uint32_t minimum_free_bytes;
} heap_pool_t;

/* 初始化会废弃池中所有旧对象，只能在没有持有者时调用。失败时不改动原池。 */
bool heap_pool_init(heap_pool_t *pool, void *storage, uint32_t bytes);
void *heap_pool_alloc(heap_pool_t *pool, uint32_t bytes);

/* 仅传入本池分配的有效指针。NULL、跨池指针和重复释放返回 false。 */
bool heap_pool_release(heap_pool_t *pool, void *ptr);

#endif
