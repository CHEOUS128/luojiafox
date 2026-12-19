#include "bsp_buzzer.h"
#include "main.h"
#include "tim.h"
#include "cmsis_os.h"

/* 校准任务每毫秒刷新请求。退出时即使未显式释放，也不会一直占用蜂鸣器。 */
static uint32_t calibration_ms;
static uint16_t calibration_psc, calibration_pwm;

void buzzer_on(uint16_t psc, uint16_t pwm)
{
    taskENTER_CRITICAL();
    calibration_ms = HAL_GetTick();
    calibration_psc = psc;
    calibration_pwm = pwm;
    taskEXIT_CRITICAL();
}

void buzzer_off(void)
{
    taskENTER_CRITICAL();
    calibration_pwm = 0;
    taskEXIT_CRITICAL();
}

void buzzer_render_hz(uint16_t hz)
{
    static uint16_t last_psc, last_period, last_pwm;
    uint16_t psc = 0, period = 0, pwm = 0;
    taskENTER_CRITICAL();
    if (calibration_pwm && HAL_GetTick() - calibration_ms < 40u)
    {
        psc = calibration_psc;
        period = 65535u;
        pwm = calibration_pwm;
    }
    else
    {
        calibration_pwm = 0;
    }
    taskEXIT_CRITICAL();

    /* 两板的 APB1 均为 HCLK / 4，TIM4 输入时钟为 PCLK1 的两倍。 */
    if (!pwm && hz >= 100u && hz <= 5000u)
    {
        psc = (uint16_t)(2u * HAL_RCC_GetPCLK1Freq() / 1000000u - 1u);
        period = (uint16_t)((1000000u + hz / 2u) / hz - 1u);
        pwm = (period + 1u) / 4u;
    }

    if (psc == last_psc && period == last_period && pwm == last_pwm)
        return;
    last_psc = psc;
    last_period = period;
    last_pwm = pwm;

    if (pwm)
    {
        htim4.Instance->PSC = psc;
        htim4.Instance->ARR = period;
    }
    htim4.Instance->CCR3 = pwm;
    htim4.Instance->EGR = TIM_EGR_UG;
}
