/**
 * @file    bl_indicator.h
 * @brief   升级 / 通信状态指示灯板级驱动（可选功能，BL_USE_INDICATOR 控制）
 * @version v1.0
 *
 * @note    本文件属板级 sdk/，只被 main.c 与 stm32f4xx_it.c 包含。
 *          图案状态由 bl_app 通过 bl_port.h 的 bl_sys_indicate() 上报；
 *          1 ms 闪烁节拍由 SysTick_Handler 调用 bl_indicator_tick() 驱动。
 *          开关关闭时下面全部退化为空宏，不产生任何代码与 RAM 占用。
 */
#ifndef BL_INDICATOR_H
#define BL_INDICATOR_H

#include "bl_port.h"

#if (BL_USE_INDICATOR != 0)

/** GPIO 初始化并置为 BOOT 慢闪图案；仅 main() 调用一次 */
void bl_indicator_init(void);

/** 1 ms 节拍，仅 SysTick_Handler 调用（中断上下文，只做计数与 GPIO 写） */
void bl_indicator_tick(void);

/** 测试/诊断可观测：当前图案与亮灭电平（不影响功能） */
uint8_t bl_indicator_state(void);
uint8_t bl_indicator_is_on(void);

#else

#define bl_indicator_init()    ((void)0)
#define bl_indicator_tick()    ((void)0)
#define bl_indicator_state()   ((uint8_t)BL_IND_OFF)
#define bl_indicator_is_on()   ((uint8_t)0U)

#endif /* BL_USE_INDICATOR */

#endif /* BL_INDICATOR_H */
