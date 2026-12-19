#include "heap_allocator.h"
#include "heap_pool.h"
#include "macro_mutex.h"

/* 只在适配层保留全局默认池和板级锁。各次调用独立保存进入前的中断状态。 */
enum
{
    DEFAULT_HEAP_BYTES = 60u * 1024u
};
static _Alignas(8) uint8_t storage[DEFAULT_HEAP_BYTES];
static heap_pool_t default_pool;

void *heap_malloc(uint32_t wanted_size)
{
    MUTEX_DECLARE(saved_state);
    MUTEX_LOCK(saved_state);
    if (!default_pool.storage)
        heap_pool_init(&default_pool, storage, sizeof(storage));
    void *ptr = heap_pool_alloc(&default_pool, wanted_size);
    MUTEX_UNLOCK(saved_state);
    return ptr;
}

void heap_free(void *ptr)
{
    MUTEX_DECLARE(saved_state);
    MUTEX_LOCK(saved_state);
    heap_pool_release(&default_pool, ptr);
    MUTEX_UNLOCK(saved_state);
}

uint32_t heap_get_free(void)
{
    MUTEX_DECLARE(saved_state);
    MUTEX_LOCK(saved_state);
    uint32_t bytes = default_pool.free_bytes;
    MUTEX_UNLOCK(saved_state);
    return bytes;
}

uint32_t heap_get_ever_free(void)
{
    MUTEX_DECLARE(saved_state);
    MUTEX_LOCK(saved_state);
    uint32_t bytes = default_pool.minimum_free_bytes;
    MUTEX_UNLOCK(saved_state);
    return bytes;
}

void heap_print_block(void)
{
    /* 与旧版默认设置一致，未配置日志时不产生 I/O。 */
#ifdef HEAP_LOG
    HEAP_LOG("free: %lu  minimum free: %lu\n", (unsigned long)heap_get_free(),
             (unsigned long)heap_get_ever_free());
#endif
}
