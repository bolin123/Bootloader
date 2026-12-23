/*
 * @Author: chenbolin@msn.cn
 * @Date: 2025-12-17 16:11:42
 * @LastEditors: chenbolin@msn.cn
 * @LastEditTime: 2025-12-17 17:31:49
 * @FilePath: \MasterControl\src\Hal\HalI2C.h
 * @Description: 
 * 
 * Copyright (c) 2025 by ${git_name_email}, All Rights Reserved. 
 */
#ifndef HAL_I2C_1_H
#define HAL_I2C_1_H

#include "HalCtype.h"

uint8_t HalI2CWriteByte(uint8_t addr, uint8_t reg, uint8_t data);
uint8_t HalI2CWriteBytes(uint8_t addr, uint8_t reg, uint8_t *data, uint8_t dlen);

uint8_t HalI2CReadByte(uint8_t addr, uint8_t reg);
uint8_t HalI2CReadBytes(uint8_t addr, uint8_t reg, uint8_t *buff, uint8_t blen);

bool HalI2CDeviceReady(uint8_t addr);
#endif

