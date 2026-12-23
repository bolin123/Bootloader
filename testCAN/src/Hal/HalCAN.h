/*
 * @Author: chenbolin@msn.cn
 * @Date: 2023-12-05 11:31:59
 * @LastEditors: chenbolin@msn.cn
 * @LastEditTime: 2023-12-12 10:25:10
 * @FilePath: \MasterControl\src\Hal\HalCAN.h
 * @Description: 
 * 
 * Copyright (c) 2023 by ${git_name_email}, All Rights Reserved. 
 */
#ifndef HAL_CAN_H
#define HAL_CAN_H

#include "HalCtype.h"

typedef enum
{
    HAL_CAN_PORT_1 = 0,
    HAL_CAN_PORT_2,
    HAL_CAN_PORT_COUNT,
}HalCANPort_t;

typedef void (*HalCANRecvData_cb)(uint8_t port, uint32_t id, uint8_t *data, uint8_t dlen);

int HalCANTest(uint32_t id, uint8_t *data, uint8_t len);
bool HalCANSendIsBusy(uint8_t port);
int HalCANSendWaitAck(uint8_t port, uint32_t id, uint8_t *data, uint8_t len, uint8_t *recvBuff);
bool HalCANSendIsBusy(uint8_t port);
int HalCANSend(uint8_t port, uint32_t id, uint8_t *data, uint8_t len);
int HalCANInitialize(HalCANRecvData_cb recvCallback);

#endif
