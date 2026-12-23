/**
 * @file    stm32f4xx_hal_msp.c
 * @brief   CAN1 / CAN2 的 MCU 级初始化（CubeMX 风格 HAL_CAN_MspInit 回调）
 * @version v1.0
 *
 * @note    F407 bxCAN 要点：
 *          - CAN2 为从机，其时钟域依赖 CAN1，使用 CAN2 前必须先使能 CAN1 时钟；
 *          - CAN2 过滤器 bank 从 SlaveStartFilterBank=14 起（bl_config.h
 *            BL_CAN2_FILTER_BANK_START），由 bl_port.c 配置；
 *          - 两路接收均使用 FIFO0，中断号 CAN1_RX0_IRQn / CAN2_RX0_IRQn；
 *          - 中断回调 HAL_CAN_RxFifo0MsgPendingCallback() 在
 *            port/f407vg/bl_port.c 中实现，覆盖 HAL 的 __weak 版本。
 */
#include "main.h"

/** CAN1 / CAN2 共用时钟使能（CAN2 依赖 CAN1 时钟） */
static void can_clk_enable(CAN_HandleTypeDef *hcan)
{
    __HAL_RCC_CAN1_CLK_ENABLE();
    if (hcan->Instance == CAN2) {
        __HAL_RCC_CAN2_CLK_ENABLE();
    }
}

/**
 * @brief  HAL_CAN_Init() 内部调用的 MSP 初始化
 */
void HAL_CAN_MspInit(CAN_HandleTypeDef *hcan)
{
    GPIO_InitTypeDef gpio;

    if (hcan == NULL) {
        return;
    }
    can_clk_enable(hcan);

    gpio.Mode      = GPIO_MODE_AF_PP;
    gpio.Pull      = GPIO_PULLUP;       /* CAN_RX 空闲为隐性高电平 */
    gpio.Speed     = GPIO_SPEED_FREQ_VERY_HIGH;
    gpio.Alternate = 0U;

    /* RX/TX 分两次调用：HAL_GPIO_Init() 按 pin 位写入，同端口重复调用互不干扰，
       这样 RX 与 TX 位于不同端口（重映射场景）时也无需改代码。 */
    if (hcan->Instance == CAN1) {
        BL_BOARD_CAN1_GPIO_CLK_EN();
        gpio.Alternate = BL_BOARD_CAN1_AF;
        gpio.Pin       = BL_BOARD_CAN1_RX_PIN;
        HAL_GPIO_Init(BL_BOARD_CAN1_RX_PORT, &gpio);
        gpio.Pin       = BL_BOARD_CAN1_TX_PIN;
        HAL_GPIO_Init(BL_BOARD_CAN1_TX_PORT, &gpio);
        HAL_NVIC_SetPriority(CAN1_RX0_IRQn, BL_BOARD_CAN_RX_PREEMPT, BL_BOARD_CAN_RX_SUB);
        HAL_NVIC_EnableIRQ(CAN1_RX0_IRQn);
				CLEAR_BIT(hcan->Instance->MCR, CAN_MCR_SLEEP);
    } else if (hcan->Instance == CAN2) {
        BL_BOARD_CAN2_GPIO_CLK_EN();
        gpio.Alternate = BL_BOARD_CAN2_AF;
        gpio.Pin       = BL_BOARD_CAN2_RX_PIN;
        HAL_GPIO_Init(BL_BOARD_CAN2_RX_PORT, &gpio);
        gpio.Pin       = BL_BOARD_CAN2_TX_PIN;
        HAL_GPIO_Init(BL_BOARD_CAN2_TX_PORT, &gpio);
        HAL_NVIC_SetPriority(CAN2_RX0_IRQn, BL_BOARD_CAN_RX_PREEMPT, BL_BOARD_CAN_RX_SUB);
        HAL_NVIC_EnableIRQ(CAN2_RX0_IRQn);
				CLEAR_BIT(hcan->Instance->MCR, CAN_MCR_SLEEP);
    } else {
        Error_Handler();
    }
}

/**
 * @brief  HAL_CAN_DeInit() 内部调用的 MSP 反初始化
 * @note   bl_can_deinit() 走的是 HAL_CAN_Stop/DeactivateNotification，
 *         不会触发本回调；此处为跳转 APP 前 HAL_DeInit 的完整性保留。
 */
void HAL_CAN_MspDeInit(CAN_HandleTypeDef *hcan)
{
    if (hcan == NULL) {
        return;
    }
    if (hcan->Instance == CAN1) {
        HAL_NVIC_DisableIRQ(CAN1_RX0_IRQn);
        HAL_GPIO_DeInit(BL_BOARD_CAN1_RX_PORT, BL_BOARD_CAN1_RX_PIN);
        HAL_GPIO_DeInit(BL_BOARD_CAN1_TX_PORT, BL_BOARD_CAN1_TX_PIN);
    } else if (hcan->Instance == CAN2) {
        HAL_NVIC_DisableIRQ(CAN2_RX0_IRQn);
        HAL_GPIO_DeInit(BL_BOARD_CAN2_RX_PORT, BL_BOARD_CAN2_RX_PIN);
        HAL_GPIO_DeInit(BL_BOARD_CAN2_TX_PORT, BL_BOARD_CAN2_TX_PIN);
    }

    /* CAN1 时钟为 CAN2 所用，仅在两路都释放时关闭；BOOT 场景保持常开更安全 */
    if (hcan->Instance == CAN2) {
        __HAL_RCC_CAN2_CLK_DISABLE();
    }
}
