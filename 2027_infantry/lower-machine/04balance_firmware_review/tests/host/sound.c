#include "sound_player.h"
#include "bsp_buzzer.h"
#include "tim.h"
#include <assert.h>
#include <stdio.h>

static uint32_t now_ms;
static test_timer_t timer;
test_timer_handle_t htim4 = {&timer};

uint32_t HAL_GetTick(void)
{
    return now_ms;
}

uint32_t HAL_RCC_GetPCLK1Freq(void)
{
    return 42000000u;
}

static void check_pwm(void)
{
    buzzer_render_hz(1000);
    assert(timer.PSC == 83u && timer.ARR == 999u && timer.CCR3 == 250u && timer.EGR == TIM_EGR_UG);
    timer.EGR = 0;
    buzzer_render_hz(1000);
    assert(timer.EGR == 0);
    buzzer_render_hz(0);
    assert(timer.CCR3 == 0);
    now_ms = UINT32_MAX - 19u;
    buzzer_on(95, 10000);
    now_ms = 19;
    buzzer_render_hz(1000);
    assert(timer.PSC == 95 && timer.ARR == 65535u && timer.CCR3 == 10000);
    now_ms = 20;
    buzzer_render_hz(1000);
    assert(timer.PSC == 83u && timer.ARR == 999u && timer.CCR3 == 250u);
    buzzer_on(31, 19999);
    buzzer_off();
    buzzer_render_hz(0);
    assert(timer.CCR3 == 0);
}

static void check_boot(bool upper)
{
    sound_player_t player;
    const uint32_t start = UINT32_MAX - 120u;
    sound_player_init(&player, upper, start);
    assert(sound_player_step(&player, start, 0, 0) == (upper ? 0 : 523));
    assert(sound_player_step(&player, start + 80u, 0, 0) == 0);
    assert(sound_player_step(&player, start + 200u, 0, 0) == (upper ? 0 : 784));
    assert(sound_player_step(&player, start + 350u, 0, 0) == 0);
    assert(sound_player_step(&player, start + 440u, 0, 0) == (upper ? 988 : 0));
    assert(sound_player_step(&player, start + 810u, 0, 0) == (upper ? 1568 : 0));
    assert(sound_player_step(&player, start + 820u, 0, 0) == 0);
    assert(sound_player_step(&player, start + 99999u, 0, 0) == 0);
}

static void check_port(bool upper, uint32_t flag, bool serial, bool tx, unsigned int pulses)
{
    sound_player_t player;
    uint16_t base = upper ? 1568 : 784;
    uint16_t tail = tx ? (upper ? 2349 : 1175) : (upper ? 1047 : 523);
    sound_player_init(&player, upper, 0);
    assert(sound_player_step(&player, 1000, flag, 0) == base);
    assert(sound_player_step(&player, 1120, flag, 0) == (serial ? 0 : base));
    assert(sound_player_step(&player, 1160, flag, 0) == base);
    assert(sound_player_step(&player, 1300, flag, 0) == 0);
    for (unsigned int i = 0; i < 3; i++)
    {
        assert(sound_player_step(&player, 1360 + 160 * i, flag, 0) == (i < pulses ? tail : 0));
        assert(sound_player_step(&player, 1450 + 160 * i, flag, 0) == 0);
    }
    assert(sound_player_step(&player, 5999, flag, 0) == 0);
    assert(sound_player_step(&player, 6000, flag, 0) == (serial ? 0 : base));
    assert(sound_player_step(&player, 7499, 0, 0) == 0);
    assert(sound_player_step(&player, 7500, 0, 0) == 1047);
    assert(sound_player_step(&player, 7600, 0, 0) == 1568);
    assert(sound_player_step(&player, 7710, 0, 0) == 0);
}

static void check_queue(void)
{
    sound_player_t player;
    const uint32_t start = UINT32_MAX - 1200u;
    sound_player_init(&player, false, start);
    uint32_t both = SOUND_CAN1_RX | SOUND_UART6_TX;
    /* 仅一次采到的错误也要排队，开机和前一个提示的尾音不能被截断。 */
    assert(sound_player_step(&player, start, both, 0) == 523);
    assert(sound_player_step(&player, start + 1000u, 0, 0) == 784);
    assert(sound_player_step(&player, start + 1360u, 0, 0) == 523);
    assert(sound_player_step(&player, start + 2100u, 0, 0) == 784);
    assert(sound_player_step(&player, start + 2220u, 0, 0) == 0);
    assert(sound_player_step(&player, start + 2780u, 0, 0) == 1175);
    assert(sound_player_step(&player, start + 3200u, 0, 0) == 1047);
    assert(sound_player_step(&player, start + 10000u, 0, 0) == 0);
}

static void check_led(void)
{
    sound_player_t player;
    sound_player_init(&player, true, 0);
    sound_player_step(&player, 0, 0, 1);
    assert(sound_player_step(&player, 1499, 0, 1) == 0);
    assert(sound_player_step(&player, 1500, 0, 1) == 1568);
    assert(sound_player_step(&player, 1870, 0, 1) == 1568);
    sound_player_step(&player, 2000, 0, 2);
    sound_player_step(&player, 2600, 0, 3);
    assert(player.led.offline);
    sound_player_step(&player, 2700, 0, 4);
    assert(!player.led.offline);
    assert(sound_player_step(&player, 4100, 0, 5) == 1047);
}

int main(void)
{
    check_pwm();
    check_queue();
    check_led();
    for (unsigned int board = 0; board < 2; ++board)
    {
        check_boot(board);
        check_port(board, SOUND_CAN1_RX, false, false, 1);
        check_port(board, SOUND_CAN1_TX, false, true, 1);
        check_port(board, SOUND_CAN2_RX, false, false, 2);
        check_port(board, SOUND_CAN2_TX, false, true, 2);
        check_port(board, SOUND_UART1_RX, true, false, 1);
        check_port(board, SOUND_UART1_TX, true, true, 1);
        check_port(board, SOUND_UART3_RX, true, false, 2);
        check_port(board, SOUND_UART3_TX, true, true, 2);
        check_port(board, SOUND_UART6_RX, true, false, 3);
        check_port(board, SOUND_UART6_TX, true, true, 3);
    }
    puts("PASS: sound boot, 20 port/direction cues, queue, rollover, reminders, recovery and PWM");
    return 0;
}
