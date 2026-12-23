/*
 * @Descripttion: 
 * @version: 
 * @Author: chenbolin@msn.cn
 * @Date: 2021-05-20 10:35:50
 * @LastEditors: chenbolin@msn.cn
 * @LastEditTime: 2025-12-17 17:35:27
 */
#ifndef HAL_COMMON_H
#define HAL_COMMON_H

#include "HalCtype.h"

#include "HalUart.h"
#include "HalGPIO.h"
#include "HalCAN.h"

int HalGetUUID(uint8_t *idBuff);
void HalWaitMs(uint32_t ms);
void HalWaitUs(uint32_t us);
uint32_t HalGetTicks(void);
void HalInterruptSet(bool enable);
void HalReboot(void);
void HalInitialize(void);
void HalPoll(void);

#define HalTimeHasPast(old, past) (HalGetTicks() - (old)) > (past)
#endif


