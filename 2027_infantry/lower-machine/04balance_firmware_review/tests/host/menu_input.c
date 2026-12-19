/* 离线界面示例。两种虚拟面板使用同一个声音试听菜单，不连接硬件。 */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

typedef struct
{
    uint32_t next_page;
    uint32_t preview;
} menu_layout_t;

typedef struct
{
    uint32_t sequence;
    uint32_t available;
    uint32_t held;
    bool valid;
} panel_sample_t;

typedef struct
{
    uint32_t sequence;
    uint32_t previous;
    uint32_t available;
    bool initialized;
} menu_reader_t;

typedef enum
{
    MENU_IDLE,
    MENU_NEXT_PAGE,
    MENU_PREVIEW
} menu_event_t;

/* 首帧与恢复帧只建立基线。新出现的键必须释放后再按才触发。 */
static menu_event_t read_menu(menu_reader_t *reader, menu_layout_t layout, panel_sample_t sample)
{
    if (!sample.valid)
    {
        reader->initialized = false;
        return MENU_IDLE;
    }
    if (reader->initialized && reader->sequence == sample.sequence)
        return MENU_IDLE;

    uint32_t pressed = sample.available & sample.held;
    uint32_t rising = reader->initialized ? pressed & ~reader->previous & reader->available : 0u;
    *reader = (menu_reader_t){sample.sequence, pressed, sample.available, true};
    if (rising & layout.next_page)
        return MENU_NEXT_PAGE;
    if (rising & layout.preview)
        return MENU_PREVIEW;
    return MENU_IDLE;
}

static void check_layout(menu_layout_t layout)
{
    menu_reader_t reader = {0};
    panel_sample_t sample = {0, layout.next_page | layout.preview, layout.next_page, true};
    assert(read_menu(&reader, layout, sample) == MENU_IDLE);
    sample.sequence++;
    sample.held = 0;
    assert(read_menu(&reader, layout, sample) == MENU_IDLE);
    sample.sequence++;
    sample.held = layout.next_page;
    assert(read_menu(&reader, layout, sample) == MENU_NEXT_PAGE);
    assert(read_menu(&reader, layout, sample) == MENU_IDLE);
    sample.sequence++;
    assert(read_menu(&reader, layout, sample) == MENU_IDLE);

    sample.valid = false;
    assert(read_menu(&reader, layout, sample) == MENU_IDLE);
    sample = (panel_sample_t){0, layout.next_page, layout.preview, true};
    assert(read_menu(&reader, layout, sample) == MENU_IDLE);
    sample.available |= layout.preview;
    sample.sequence++;
    assert(read_menu(&reader, layout, sample) == MENU_IDLE);
    sample.held = 0;
    sample.sequence++;
    assert(read_menu(&reader, layout, sample) == MENU_IDLE);
    sample.held = layout.preview;
    sample.sequence++;
    assert(read_menu(&reader, layout, sample) == MENU_PREVIEW);
}

int main(void)
{
    const menu_layout_t compact = {.next_page = 1u, .preview = 2u};
    const menu_layout_t extended = {.next_page = 32u, .preview = 8u};
    check_layout(compact);
    check_layout(extended);
    puts("PASS: two virtual menu layouts, held keys, duplicates, absent keys and reconnect");
    return 0;
}
