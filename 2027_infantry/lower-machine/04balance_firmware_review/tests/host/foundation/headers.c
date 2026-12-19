#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/* 在调用方已有 pack(2) 的情况下，两个头文件都必须恢复调用方对齐。 */
#pragma pack(push, 2)
#include "rm_client_ui.h"
#include "rm_client_ui.h"
#if defined(Robot_ID) || defined(UI_SOF) || defined(__FALSE)
#error "Display API leaks private definitions"
#endif
struct after_public
{
    uint8_t a;
    uint32_t b;
};
#include "rm_ui_wire.h"
struct after_private
{
    uint8_t a;
    uint32_t b;
};
#pragma pack(pop)

_Static_assert(offsetof(struct after_public, b) == 2, "Public pack leaked");
_Static_assert(offsetof(struct after_private, b) == 2, "Internal pack leaked");
_Static_assert(offsetof(String_Data, show_Data) == 15, "Text data moved");
_Static_assert(offsetof(Float_Data, graph_Float) == 11, "Numeric data moved");

int main(void)
{
    puts("PASS: standalone UI headers, layout sizes and nested packing");
    return 0;
}
