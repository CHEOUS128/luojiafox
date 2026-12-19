#include "heap_pool.h"
#include <stddef.h>
#include <string.h>

/* 用相对偏移表示空闲链，主机与板上都采用 8 字节块头。长度包含块头。 */
typedef struct
{
    uint32_t size;
    uint32_t next;
} block_t;

enum
{
    ALIGNMENT = 8,
    MIN_SPLIT = 2 * sizeof(block_t)
};
#define NO_BLOCK UINT32_MAX
#define IN_USE (UINT32_C(1) << 31)

_Static_assert(sizeof(block_t) == ALIGNMENT, "Block header must preserve payload alignment");

/* 字节缓冲区没有 block_t 的有效类型。固定长度复制也适用于非结构体数组。 */
static block_t read_block(const heap_pool_t *pool, uint32_t offset)
{
    block_t block;
    memcpy(&block, pool->storage + offset, sizeof(block));
    return block;
}

static void write_block(heap_pool_t *pool, uint32_t offset, block_t block)
{
    memcpy(pool->storage + offset, &block, sizeof(block));
}

bool heap_pool_init(heap_pool_t *pool, void *storage, uint32_t bytes)
{
    if (!pool || !storage || bytes >= IN_USE)
        return false;

    const uint32_t padding = (ALIGNMENT - (uintptr_t)storage % ALIGNMENT) % ALIGNMENT;
    if (bytes < padding + 3 * ALIGNMENT)
        return false;

    /* 延续原分配器的容量口径，末尾留出一个块头。 */
    const uint32_t capacity = (bytes - padding) / ALIGNMENT * ALIGNMENT - sizeof(block_t);
    *pool = (heap_pool_t){.storage = (uint8_t *)storage + padding,
                          .capacity = capacity,
                          .first_free = 0,
                          .free_bytes = capacity,
                          .minimum_free_bytes = capacity};
    write_block(pool, 0, (block_t){capacity, NO_BLOCK});
    return true;
}

static void link_after(heap_pool_t *pool, uint32_t previous, uint32_t next)
{
    if (previous == NO_BLOCK)
        pool->first_free = next;
    else
    {
        block_t block = read_block(pool, previous);
        block.next = next;
        write_block(pool, previous, block);
    }
}

void *heap_pool_alloc(heap_pool_t *pool, uint32_t bytes)
{
    if (!pool || !pool->storage || !bytes || bytes > pool->free_bytes)
        return NULL;

    const uint32_t needed = (bytes + sizeof(block_t) + ALIGNMENT - 1) / ALIGNMENT * ALIGNMENT;
    uint32_t previous = NO_BLOCK;
    uint32_t offset = pool->first_free;
    while (offset != NO_BLOCK)
    {
        block_t block = read_block(pool, offset);
        if (block.size >= needed)
        {
            /* 首次适配。过小的尾块留给本次申请，释放时一并归还。 */
            uint32_t next = block.next;
            if (block.size - needed > MIN_SPLIT)
            {
                next = offset + needed;
                write_block(pool, next, (block_t){block.size - needed, block.next});
                block.size = needed;
            }
            link_after(pool, previous, next);
            write_block(pool, offset, (block_t){block.size | IN_USE, NO_BLOCK});
            pool->free_bytes -= block.size;
            if (pool->free_bytes < pool->minimum_free_bytes)
                pool->minimum_free_bytes = pool->free_bytes;
            return pool->storage + offset + sizeof(block_t);
        }
        previous = offset;
        offset = block.next;
    }
    return NULL;
}

/* 空闲链保持地址递增。先向右合并，再接入左侧，两个方向可同时合并。 */
static void insert_free(heap_pool_t *pool, uint32_t offset, uint32_t size)
{
    uint32_t left = NO_BLOCK;
    uint32_t right = pool->first_free;
    while (right != NO_BLOCK && right < offset)
    {
        left = right;
        right = read_block(pool, right).next;
    }

    if (offset + size == right)
    {
        const block_t adjacent = read_block(pool, right);
        size += adjacent.size;
        right = adjacent.next;
    }
    if (left != NO_BLOCK)
    {
        const block_t adjacent = read_block(pool, left);
        if (left + adjacent.size == offset)
        {
            write_block(pool, left, (block_t){adjacent.size + size, right});
            return;
        }
    }
    write_block(pool, offset, (block_t){size, right});
    link_after(pool, left, offset);
}

bool heap_pool_release(heap_pool_t *pool, void *ptr)
{
    if (!pool || !pool->storage || !ptr)
        return false;

    const uintptr_t distance = (uintptr_t)ptr - (uintptr_t)pool->storage;
    if (distance < sizeof(block_t) || distance >= pool->capacity || distance % ALIGNMENT)
        return false;

    const uint32_t offset = (uint32_t)distance - sizeof(block_t);
    const block_t block = read_block(pool, offset);
    const uint32_t size = block.size & ~IN_USE;
    if (!(block.size & IN_USE) || block.next != NO_BLOCK || size < 2 * ALIGNMENT || size % ALIGNMENT ||
        size > pool->capacity - offset)
        return false;

    /* 合并前先清除此块的分配标记，即使与左侧合并也不能再次释放。 */
    write_block(pool, offset, (block_t){size, NO_BLOCK});
    insert_free(pool, offset, size);
    pool->free_bytes += size;
    return true;
}
