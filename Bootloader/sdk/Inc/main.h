/**
 * @file    main.h
 * @brief   Bootloader 工程入口公共头（CubeMX 风格）
 * @note    本工程不使用 CubeMX 的 DevID/串口等外设，仅保留 CAN1/CAN2、
 *          可选 IWDG 与系统时钟；位时间与分区参数分别见 bl_config.h。
 */
#ifndef __MAIN_H
#define __MAIN_H

#ifdef __cplusplus
extern "C" {
#endif

#include "stm32f4xx_hal.h"
#include "bl_board.h"

/* port/f407vg/bl_port.c 通过 extern 引用的句柄，由 sdk/Src/main.c 定义 */
extern CAN_HandleTypeDef hcan1;
extern CAN_HandleTypeDef hcan2;
#if (BL_BOARD_USE_IWDG != 0)
extern IWDG_HandleTypeDef hiwdg;
#endif

void Error_Handler(void);

#ifdef __cplusplus
}
#endif

#endif /* __MAIN_H */
