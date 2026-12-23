/*
 * @Author: chenbolin@msn.cn
 * @Date: 2025-12-17 16:11:38
 * @LastEditors: chenbolin@msn.cn
 * @LastEditTime: 2025-12-17 17:30:57
 * @FilePath: \MasterControl\src\Hal\HalI2C.c
 * @Description:
 *
 * Copyright (c) 2025 by ${git_name_email}, All Rights Reserved.
 */
#include "HalI2C.h"

extern I2C_HandleTypeDef hi2c3;

uint8_t HalI2CWriteBytes(uint8_t addr, uint8_t reg, uint8_t *data, uint8_t dlen)
{
    if (HAL_I2C_GetState(&hi2c3) == HAL_I2C_STATE_READY)
    {
        int ret = HAL_I2C_Mem_Write(&hi2c3, addr, reg, I2C_MEMADD_SIZE_16BIT, data, dlen, 1000);
        return (ret == HAL_OK);
    }

    return 0;
}

uint8_t HalI2CWrite(uint8_t addr, uint8_t reg, uint8_t data)
{
    uint8_t wdata = data;
    return HalI2CWriteBytes(addr, reg, &wdata, 1);
}

uint8_t HalI2CReadBytes(uint8_t addr, uint8_t reg, uint8_t *buff, uint8_t blen)
{
    HAL_StatusTypeDef ret;

    if (HAL_I2C_GetState(&hi2c3) == HAL_I2C_STATE_READY)
    {
        ret = HAL_I2C_Mem_Read(&hi2c3, addr, reg, I2C_MEMADD_SIZE_16BIT, buff, blen, 1000);

        return (ret == HAL_OK);
    }
    return 0;
}

uint8_t HalI2CReadByte(uint8_t addr, uint8_t reg)
{
    uint8_t data;
    HalI2CReadBytes(addr, reg, &data, 1);
    return data;
}

bool HalI2CDeviceReady(uint8_t addr)
{
    return HAL_I2C_IsDeviceReady(&hi2c3, addr, 3, 200);
}
