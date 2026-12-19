#ifndef LUOJIAFOX_LINUX_HOST_TYPES_ADAPTER_H
#define LUOJIAFOX_LINUX_HOST_TYPES_ADAPTER_H

/* Test-only LP64 adapter. It is never part of an ARM firmware target. */
#if !defined(LUOJIAFOX_LP64_HOST_TEST) || !defined(__linux__) || !defined(__x86_64__)
#error "This adapter is only for explicit Linux x86_64 host regression tests"
#endif

#include <stdint.h>

/* The production header's int64_t uses long long (ARM ILP32/Windows LLP64).
 * Linux LP64 stdint.h uses long. Both are 64 bits, but typedef names conflict.
 * Supply the same-width host typedefs without changing the production header. */
#ifndef FIRMWARE_TYPES_H
#define FIRMWARE_TYPES_H
typedef unsigned char bool_t;
typedef float fp32;
typedef double fp64;
#endif

_Static_assert(sizeof(long) == 8 && sizeof(void *) == 8, "LP64 host required");
_Static_assert(sizeof(int8_t) == 1 && sizeof(int16_t) == 2 && sizeof(int32_t) == 4 && sizeof(int64_t) == 8, "host integer widths");
_Static_assert(sizeof(uint8_t) == 1 && sizeof(uint16_t) == 2 && sizeof(uint32_t) == 4 && sizeof(uint64_t) == 8, "host unsigned widths");
_Static_assert(sizeof(fp32) == 4 && sizeof(fp64) == 8, "host floating widths");

#endif
