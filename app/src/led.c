#include "sys.h"
#include "sysfunc.h"

/*******************************************************************************
 * Name        : GPIO_Configuration
 * Descript    : LED GPIO 初始化函数
 * Input       : no
 * Output      : no
 * Note        : 使用 sys.c 提供的 GPIO 配置接口初始化 PC0 作为 LED 推挽输出
 *******************************************************************************/
void GPIO_Configuration(void)
{
    EnableGPIO_PeriphClock(LED);
    sys_gpio_set(LED_GPIO_PORT,
                 LED_GPIO_PIN,
                 SYS_GPIO_MODE_OUT,
                 SYS_GPIO_OTYPE_PP,
                 SYS_GPIO_SPEED_MID,
                 SYS_GPIO_PUPD_PU);
    sys_gpio_pin_set(LED_GPIO_PORT, LED_GPIO_PIN, 1u);
}

/*******************************************************************************
 * Name        : led_init
 * Descript    : LED 初始化函数
 * Input       : no
 * Output      : no
 * Note        : 调用 GPIO_Configuration 完成 LED 对应引脚初始化
 *******************************************************************************/
void led_init(void)
{
    GPIO_Configuration();
}

/*******************************************************************************
 * Name        : LED_Blink
 * Descript    : LED 闪烁函数
 * Input       : frequency: 闪烁频率, 单位 Hz
 * Output      : no
 * Note        : 按给定频率切换 PC0 对应 LED 的亮灭状态, frequency 为 0 时直接返回
 *******************************************************************************/
void LED_Blink(uint32_t frequency)
{
    static uint8_t blink = 0u;
    uint32_t half_period_ms;

    if (frequency == 0u)
    {
        return;
    }

    half_period_ms = 500u / frequency;
    if (half_period_ms == 0u)
    {
        half_period_ms = 1u;
    }

    if (blink == 0u)
    {
        LED_ON;
        blink = 1u;
    }
    else
    {
        LED_OFF;
        blink = 0u;
    }

    OSTimeDly((uint16_t)half_period_ms);
}

#if defined(__ICCARM__)
#pragma location=".RamFunc"
#endif
/*******************************************************************************
 * Name        : APP_TASK_MAIN_RamLedBlink
 * Descript    : APP_TASK_MAIN RAM 闪灯测试函数
 * Input       : frequency: 闪烁频率, 单位 Hz
 * Output      : no
 * Note        : IAR 下放入 .RamFunc 段, 行为与 LED_Blink 一致, 用于主 SRAM 断点测试。
 *******************************************************************************/
void APP_TASK_MAIN_RamLedBlink(uint32_t frequency)
{
    static uint8_t blink = 0u;
    uint32_t half_period_ms;

    if (frequency == 0u)
    {
        return;
    }

    half_period_ms = 500u / frequency;
    if (half_period_ms == 0u)
    {
        half_period_ms = 1u;
    }

    if (blink == 0u)
    {
        LED_ON;
        blink = 1u;
    }
    else
    {
        LED_OFF;
        blink = 0u;
    }

    OSTimeDly((uint16_t)half_period_ms);
}
