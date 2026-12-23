/**
 * @file    bl_board.h
 * @brief   GD32F407VGT6 / STM32F407VGT6 板级可配置参数（硬件适配唯一入口）
 * @version v1.1
 *
 * @note    方案 2.2.1 / I-02 / bl_config.h 要求：
 *          - SYSCLK 168 MHz、APB1 42 MHz、HSE 8 MHz（APB1 决定 CAN 位时间）；
 *          - CAN1 / CAN2 均为 bxCAN，位时间 21/6/1/1，250 kbps @ 87.5%；
 *          - 出厂 Node_ID 固化在 BOOT 区末尾 8 字节（0x0800FFF8），由分散加载保留。
 *
 * @note    【移植必改】换板卡时只改本文件的引脚/晶振宏，不要改 bl_app/ 与 port/f407vg/。
 *          引脚必须与板上 CAN 收发器接线一致；AF 复用功能为 GPIO_AF9_CAN1 / GPIO_AF9_CAN2。
 *
 * @note    【GD32F407VGT6 实测板】
 *          - PLL 取 PLLM=4 / PLLN=168 / PLLP=2（VCO 输入 2 MHz），与本机已验证的
 *            GD32F4_LORA_TEST CubeMX 工程一致；GD32 的 PLL 输入分频不宜取到 1 MHz。
 *          - GD32 Flash 为零等待架构，168 MHz 下无需 5 WS，但沿用 FLASH_LATENCY_5
 *            已在本机 GD32 板验证可运行，故保留；ST 专有 REVID/预取逻辑见 main.c。
 *          - 升级/通信状态指示灯：PC2，开关由 bl_port.h 的 BL_USE_INDICATOR 统一控制。
 */
#ifndef BL_BOARD_H
#define BL_BOARD_H

#include <stdint.h>
#include "bl_port.h"      /* BL_USE_INDICATOR 总开关、blIndState_t */

/* ==========================================================================
 * 1. 时钟（与 sdk/Src/main.c 的 SystemClock_Config 必须同步）
 * ========================================================================== */
#define BL_BOARD_HSE_HZ             8000000UL    /* 外部晶振 8 MHz */
#define BL_BOARD_SYSCLK_HZ          168000000UL
#define BL_BOARD_APB1_CLK_HZ        42000000UL   /* = bl_config.h BL_CAN_APB1_CLK_HZ */
#define BL_BOARD_APB2_CLK_HZ        84000000UL
#define BL_BOARD_PLLM               4U
#define BL_BOARD_PLLN               168U
#define BL_BOARD_PLLP               2U            /* RCC_PLLP_DIV2 */
#define BL_BOARD_PLLQ               7U
#define BL_BOARD_FLASH_LATENCY      FLASH_LATENCY_5

/* 编译期校验：APB1 必须与 bl_config.h 的位时间基准一致 */
#define BL_BOARD_STATIC_ASSERT(name, cond) typedef char bl_board_assert_##name[((cond) ? 1 : -1)]
#include "bl_config.h"
BL_BOARD_STATIC_ASSERT(apb1_clk, (BL_BOARD_APB1_CLK_HZ == BL_CAN_APB1_CLK_HZ));
BL_BOARD_STATIC_ASSERT(sysclk,   (BL_BOARD_SYSCLK_HZ / 4U) == BL_BOARD_APB1_CLK_HZ);
BL_BOARD_STATIC_ASSERT(hse_pll, (BL_BOARD_HSE_HZ / BL_BOARD_PLLM * BL_BOARD_PLLN \
                                  / BL_BOARD_PLLP) == BL_BOARD_SYSCLK_HZ);
BL_BOARD_STATIC_ASSERT(pll_input, (BL_BOARD_HSE_HZ / BL_BOARD_PLLM) == 2000000UL);

/* ==========================================================================
 * 2. CAN 引脚（默认：CAN1 = PA11/PA12，CAN2 = PB5/PB6，均为 AF9）
 *    LQFP100 可选重映射：
 *      CAN1 RX -> PA11 / PB8 / PD0 ; CAN1 TX -> PA12 / PB9 / PD1
 *      CAN2 RX -> PB5  / PB12      ; CAN2 TX -> PB6  / PB13
 * ========================================================================== */
#define BL_BOARD_CAN1_RX_PORT        GPIOA
#define BL_BOARD_CAN1_RX_PIN         GPIO_PIN_11
#define BL_BOARD_CAN1_TX_PORT        GPIOA
#define BL_BOARD_CAN1_TX_PIN         GPIO_PIN_12
#define BL_BOARD_CAN1_GPIO_CLK_EN()  __HAL_RCC_GPIOA_CLK_ENABLE()
#define BL_BOARD_CAN1_AF             GPIO_AF9_CAN1

#define BL_BOARD_CAN2_RX_PORT        GPIOB
#define BL_BOARD_CAN2_RX_PIN         GPIO_PIN_5
#define BL_BOARD_CAN2_TX_PORT        GPIOB
#define BL_BOARD_CAN2_TX_PIN         GPIO_PIN_6
#define BL_BOARD_CAN2_GPIO_CLK_EN()  __HAL_RCC_GPIOB_CLK_ENABLE()
#define BL_BOARD_CAN2_AF             GPIO_AF9_CAN2

/* ==========================================================================
 * 3. CAN 位时间（唯一真值在 port/f407vg/bl_config.h，此处仅做一致性断言）
 * ========================================================================== */
BL_BOARD_STATIC_ASSERT(can_prescaler, (BL_CAN_PRESCALER == 21U));
BL_BOARD_STATIC_ASSERT(can_bs1,       (BL_CAN_BS1_TQ == 6U));
BL_BOARD_STATIC_ASSERT(can_bs2,       (BL_CAN_BS2_TQ == 1U));
BL_BOARD_STATIC_ASSERT(can_sjw,       (BL_CAN_SJW_TQ == 1U));
BL_BOARD_STATIC_ASSERT(can_baud,      (BL_CAN_BAUD == 250000UL));
BL_BOARD_STATIC_ASSERT(can_sample,    (BL_CAN_SAMPLE_POINT_Q8 == 224U));
BL_BOARD_STATIC_ASSERT(can_channels, (BL_CAN_CHANNEL_CNT == 2U));

/* ==========================================================================
 * 4. NVIC 优先级（Cortex-M4 仅用 4 bit，HAL 优先级组 4 = 0~15）
 *    CAN 接收中断不可被 SysTick 抢占过久，避免 48 B 块连发时丢帧。
 * ========================================================================== */
#define BL_BOARD_NVIC_PRIGROUP       NVIC_PRIORITYGROUP_4
#define BL_BOARD_CAN_RX_PREEMPT      1U
#define BL_BOARD_CAN_RX_SUB          0U

/* ==========================================================================
 * 5. 独立看门狗（可选）
 *    置 1 时需同步定义 BL_PORT_USE_IWDG=1（Keil Define 中加），
 *    并使 sdk/Src/main.c 的 MX_IWDG_Init() 生效；超时约 2 s。
 * ========================================================================== */
#ifndef BL_BOARD_USE_IWDG
#define BL_BOARD_USE_IWDG           0
#endif
#define BL_BOARD_IWDG_PRESCALER     IWDG_PRESCALER_32
#define BL_BOARD_IWDG_RELOAD        2000U         /* 32 kHz / 32 = 1 kHz → 2 s */

/* ==========================================================================
 * 6. 升级 / 通信状态指示灯（PC2）
 *
 *    开关：BL_USE_INDICATOR（定义于 bl_port.h，默认 0 = 关闭且代码完全不编译）
 *      开启方式 A：Keil 工程 Options → C/C++ → Define 追加 「,BL_USE_INDICATOR=1」
 *      开启方式 B：把 bl_port.h 中 BL_USE_INDICATOR 的默认值改为 1
 *    关闭时：不生成 GPIO 初始化、不生成 1 ms 节拍、bl_app 无事件挂接，零代码零开销。
 *
 *    引脚：PC2，推挽输出；BL_BOARD_LED_ON_STATE 决定亮电平（低电平点亮则改为 GPIO_PIN_RESET）。
 *    图案半周期见下方宏，由 sdk/Src/bl_indicator.c 消费。
 * ========================================================================== */
#define BL_BOARD_USE_LED            BL_USE_INDICATOR

#if (BL_USE_INDICATOR != 0)
#define BL_BOARD_LED_PORT           GPIOC
#define BL_BOARD_LED_PIN            GPIO_PIN_2
#define BL_BOARD_LED_CLK_EN()       __HAL_RCC_GPIOC_CLK_ENABLE()
#define BL_BOARD_LED_ON_STATE       GPIO_PIN_SET
#define BL_BOARD_LED_OFF_STATE      GPIO_PIN_RESET

#define BL_BOARD_LED_PULSE_MS       40U    /* 通信单帧脉冲点亮时长 */
#define BL_BOARD_LED_HALF_BOOT      500U   /* BOOT 驻留：1 Hz 慢闪 */
#define BL_BOARD_LED_HALF_READY     250U   /* 握手/就绪：2 Hz */
#define BL_BOARD_LED_HALF_UPGRADE   60U    /* 升级传输：约 8 Hz 快闪 */
#define BL_BOARD_LED_HALF_VERIFY    125U   /* 校验：4 Hz */
#define BL_BOARD_LED_HALF_COPY      125U   /* 搬运：4 Hz */
#define BL_BOARD_LED_HALF_ERROR     50U    /* 故障：10 Hz 急闪 */
#endif

#endif /* BL_BOARD_H */
