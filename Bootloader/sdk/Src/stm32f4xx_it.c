/**
 * @file    stm32f4xx_it.c
 * @brief   Cortex-M4 异常 + CAN FIFO0 接收中断
 * @note    接收链路：CANx_RX0_IRQHandler → HAL_CAN_IRQHandler()
 *          → HAL_CAN_RxFifo0MsgPendingCallback()（port/f407vg/bl_port.c）
 *          → port_rx_push() 环形缓冲 → bl_can_poll()/bl_can_recv()。
 *          中断内只做取帧与入队，不解析协议、不写 Flash（bl_port.h 调用上下文约束）。
 */
#include "main.h"
#include "stm32f4xx_it.h"
#include "bl_indicator.h"

/* ---------------- Cortex-M4 异常 ---------------- */
void NMI_Handler(void)
{
}

/** Bootloader 阶段异常不跳转 APP，复位重试 */
void HardFault_Handler(void)
{
    NVIC_SystemReset();
    for (;;) {
    }
}

void MemManage_Handler(void)
{
    for (;;) {
    }
}

void BusFault_Handler(void)
{
    for (;;) {
    }
}

void UsageFault_Handler(void)
{
    for (;;) {
    }
}

void SVC_Handler(void)
{
}

void DebugMon_Handler(void)
{
}

void PendSV_Handler(void)
{
}

/** HAL 1 ms 时基：bl_sys_ticks() → HAL_GetTick()；同时驱动可选指示灯节拍 */
void SysTick_Handler(void)
{
    HAL_IncTick();
    bl_indicator_tick();   /* BL_USE_INDICATOR=0 时为空宏 */
}

/* ---------------- CAN 接收 ---------------- */
void CAN1_RX0_IRQHandler(void)
{
    HAL_CAN_IRQHandler(&hcan1);
}

void CAN2_RX0_IRQHandler(void)
{
    HAL_CAN_IRQHandler(&hcan2);
}
