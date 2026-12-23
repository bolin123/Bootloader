/*
 * @Author: chenbolin@msn.cn
 * @Date: 2026-09-18 16:09:46
 * @LastEditors: chenbolin@msn.cn
 * @LastEditTime: 2026-11-11 10:06:46
 * @FilePath: \Control\src\App\UserMain.c
 * @Description:
 *
 * Copyright (c) 2026 by ${git_name_email}, All Rights Reserved.
 */

#include "Hal.h"

typedef struct
{
	uint8_t port;
	uint32_t pid;
	uint8_t data[8];
	uint8_t dlen;
}RecvData_t;

static RecvData_t g_recvData;
static void recvCallback(uint8_t port, uint32_t id, uint8_t *data, uint8_t dlen)
{
	g_recvData.port = port;
	g_recvData.pid = id;
	g_recvData.dlen = dlen;
	memcpy(g_recvData.data, data, dlen);
}

void UserMainInitialize(void)
{
	HalCANInitialize(recvCallback);
}

void UserMainPoll(void)
{
	static uint32_t lastTime;
	static uint8_t ioLevel = 0;
	uint8_t data[8] = {1, 2,3,4,5,6,7,8};
	if(HalTimeHasPast(lastTime, 200))
	{
		HalCANSend(HAL_CAN_PORT_1, 0x200, data, sizeof(data));
		HalGPIOSetLevel(0x22, ioLevel);
		ioLevel = !ioLevel;
		lastTime = HalGetTicks();
	}
}
