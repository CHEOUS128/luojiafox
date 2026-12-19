#ifndef HEAP_ALLOCATOR_H
#define HEAP_ALLOCATOR_H

#include <stdint.h>

/* 默认池按需初始化。统计值含空闲块头，第一次申请前为 0。 */
void *heap_malloc(uint32_t wanted_size);
void heap_free(void *ptr);
uint32_t heap_get_free(void);
uint32_t heap_get_ever_free(void);
void heap_print_block(void);

#endif
