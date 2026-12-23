/*
 * @Descripttion: 
 * @version: 
 * @Author: chenbolin@msn.cn
 * @Date: 2021-05-27 16:08:03
 * @LastEditors: chenbolin@msn.cn
 * @LastEditTime: 2024-05-02 12:16:09
 */
#include "Hal.h"

//redirect "printf()"
int fputc(int ch, FILE *f)
{
    // uint8_t data = (uint8_t)ch;
    // HalUartWrite(HAL_SERAIL_PORT_LOGTXT, &data, 1);
	return ch;
}

int HalGetUUID(uint8_t *idBuff)
{
    uint32_t uid[3];

    uid[0] = HAL_GetUIDw0();
    uid[1] = HAL_GetUIDw1();
    uid[2] = HAL_GetUIDw2();
    memcpy(idBuff, (uint8_t *)uid, sizeof(uid));
    return sizeof(uid);
}

uint32_t HalGetTicks(void)
{
    return HAL_GetTick();
}

void HalInterruptSet(bool enable)
{
    if(enable)
    {
        __enable_irq();
    }
    else
    {
        __disable_irq(); 
    }
}

void HalReboot(void)
{
    __set_FAULTMASK(1); 
    NVIC_SystemReset();
}

void HalWaitMs(uint32_t ms)
{
    HAL_Delay(ms);
}

void HalWaitUs(uint32_t us)
{
    /* 使用 DWT 循环计数器实现微秒级延时，不需要占用定时器
     * 前提：SystemClock_Config 已配置 SYSCLK（此处 168 MHz）*/
    uint32_t ticks = us * (SystemCoreClock / 1000000u);
    uint32_t start = DWT->CYCCNT;
    /* 如果 DWT 未启用，先启用 */
    if (!(CoreDebug->DEMCR & CoreDebug_DEMCR_TRCENA_Msk))
    {
        CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
        DWT->CYCCNT = 0u;
        DWT->CTRL  |= DWT_CTRL_CYCCNTENA_Msk;
        start = DWT->CYCCNT;
    }
    while ((DWT->CYCCNT - start) < ticks) {}
}


void HalInitialize(void)
{  

}

void HalPoll(void)
{
}

