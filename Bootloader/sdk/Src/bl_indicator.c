/**
 * @file    bl_indicator.c
 * @brief   升级 / 通信状态指示灯：实现 bl_port.h 可选接口 #26 bl_sys_indicate()
 * @version v1.0
 *
 * @note    引脚与亮电平来自 sdk/Inc/bl_board.h（当前硬件：PC2，高电平点亮）。
 *          图案半周期由 BL_BOARD_LED_HALF_* 配置；节拍来自 SysTick 1 ms 中断，
 *          不占用任何硬件定时器，不影响 CAN 中断优先级与 HAL 时基。
 *
 * @note    BL_USE_INDICATOR=0 时本文件仅保留 bl_sys_indicate() 的空实现，
 *          保证 bl_port.h 的 26 个 ABI 符号始终闭合；其余代码全部编译期消除。
 */
#include "bl_indicator.h"

#if (BL_USE_INDICATOR != 0)

#include "main.h"
#include "bl_board.h"

typedef enum {
    IND_PAT_BLINK = 0U,
    IND_PAT_ON,
    IND_PAT_OFF
} indPatMode_t;

typedef struct {
    uint16_t   halfMs;    /* 翻转半周期（ms），仅 BLINK 有效 */
    uint8_t    mode;      /* indPatMode_t */
    uint8_t    reserved;
} indPattern_t;

/* 与 blIndState_t 顺序严格一一对应；BL_IND_COMM 是事件而不是常驻图案 */
static const indPattern_t s_pattern[BL_IND_MAX] = {
    { 0U,                          IND_PAT_OFF,   0U }, /* BL_IND_OFF */
    { BL_BOARD_LED_HALF_BOOT,      IND_PAT_BLINK, 0U }, /* BL_IND_BOOT */
    { BL_BOARD_LED_HALF_READY,     IND_PAT_BLINK, 0U }, /* BL_IND_READY */
    { 0U,                          IND_PAT_OFF,   0U }, /* BL_IND_COMM（事件） */
    { BL_BOARD_LED_HALF_UPGRADE,   IND_PAT_BLINK, 0U }, /* BL_IND_UPGRADING */
    { BL_BOARD_LED_HALF_VERIFY,    IND_PAT_BLINK, 0U }, /* BL_IND_VERIFY */
    { BL_BOARD_LED_HALF_COPY,      IND_PAT_BLINK, 0U }, /* BL_IND_COPYING */
    { 0U,                          IND_PAT_ON,    0U }, /* BL_IND_SUCCESS */
    { BL_BOARD_LED_HALF_ERROR,     IND_PAT_BLINK, 0U }  /* BL_IND_ERROR */
};

static volatile uint8_t s_state;
static volatile uint8_t s_on;
static uint16_t         s_elapsed;
static uint8_t          s_pulseMs;

/** 输出电平：把「亮/灭」翻译成板级有效电平 */
static void ind_set(uint8_t on)
{
    s_on = on;
    HAL_GPIO_WritePin(BL_BOARD_LED_PORT, BL_BOARD_LED_PIN,
                      (on != 0U) ? BL_BOARD_LED_ON_STATE : BL_BOARD_LED_OFF_STATE);
}

void bl_indicator_init(void)
{
    GPIO_InitTypeDef gpio;

    BL_BOARD_LED_CLK_EN();
    gpio.Pin   = BL_BOARD_LED_PIN;
    gpio.Mode  = GPIO_MODE_OUTPUT_PP;
    gpio.Pull  = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(BL_BOARD_LED_PORT, &gpio);

    s_state   = (uint8_t)BL_IND_BOOT;
    s_elapsed = 0U;
    s_pulseMs = 0U;
    ind_set(0U);
}

void bl_sys_indicate(blIndState_t st)
{
    if ((uint32_t)st >= (uint32_t)BL_IND_MAX) {
        return;
    }

    if (st == BL_IND_COMM) {
        /* 通信脉冲只在等待/就绪图案下生效；升级、校验、完成、故障图案优先 */
        if ((s_state == (uint8_t)BL_IND_BOOT) ||
            (s_state == (uint8_t)BL_IND_READY)) {
            s_pulseMs = (uint8_t)BL_BOARD_LED_PULSE_MS;
            ind_set(1U);
        }
        return;
    }

    s_state   = (uint8_t)st;
    s_pulseMs = 0U;
    s_elapsed = 0U;
    switch (s_pattern[(uint32_t)st].mode) {
    case IND_PAT_ON:  ind_set(1U); break;
    case IND_PAT_OFF: ind_set(0U); break;
    default:          ind_set(0U); break;   /* BLINK 从灭开始，半周期后翻转 */
    }
}

void bl_indicator_tick(void)
{
    const indPattern_t *p;

    if (s_pulseMs > 0U) {
        s_pulseMs--;
        if (s_pulseMs == 0U) {
            s_elapsed = 0U;
            ind_set(0U);        /* 脉冲结束，回到基础图案 */
        }
        return;
    }

    p = &s_pattern[s_state];
    if ((p->mode == IND_PAT_BLINK) && (p->halfMs > 0U)) {
        s_elapsed++;
        if (s_elapsed >= p->halfMs) {
            s_elapsed = 0U;
            ind_set((uint8_t)((s_on == 0U) ? 1U : 0U));
        }
    }
}

uint8_t bl_indicator_state(void)
{
    return s_state;
}

uint8_t bl_indicator_is_on(void)
{
    return s_on;
}

#else  /* BL_USE_INDICATOR == 0 */

void bl_sys_indicate(blIndState_t st)
{
    (void)st;   /* 空实现：保持 ABI 符号闭合，调用点已被编译期消除 */
}

#endif /* BL_USE_INDICATOR */
