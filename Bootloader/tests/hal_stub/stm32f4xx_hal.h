/**
 * @file    stm32f4xx_hal.h
 * @brief   PC 端编译/自检用 HAL 桩（仅 tests 使用，不参与 Keil 构建）
 * @note    目的：在没有 ARM 工具链时用 gcc -std=c99 -Wall -Wextra -Werror -pedantic
 *          验证 sdk/、bl_app/、port/f407vg/ 的语法、类型与符号闭合。
 *          本桩只覆盖工程实际调用到的 HAL 子集，行为均为可观测的空实现。
 */
#ifndef PC_STUB_STM32F4XX_HAL_H
#define PC_STUB_STM32F4XX_HAL_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---------- 基础 ---------- */
#define HAL_OK                     0U
#define HAL_ERROR                  1U
#define ENABLE                     1U
#define DISABLE                    0U
#define FLASH_BASE                 0x08000000UL
#define SRAM_BASE                  0x20000000UL

typedef enum { RESET = 0U, SET = 1U } FlagStatus;
/* 与 STM32CubeF4 V1.28.3 stm32f4xx_hal_can.h 完全一致 */
typedef enum { HAL_CAN_STATE_RESET = 0U, HAL_CAN_STATE_READY = 1U,
               HAL_CAN_STATE_LISTENING = 2U, HAL_CAN_STATE_SLEEP_PENDING = 3U,
               HAL_CAN_STATE_SLEEP_ACTIVE = 4U, HAL_CAN_STATE_ERROR = 5U
             } HAL_CAN_StateTypeDef;

#define CAN_IT_RX_FIFO0_MSG_PENDING   0x00000002UL
#define CAN_ID_STD                    0x00000000UL
#define CAN_RTR_DATA                  0x00000000UL
#define CAN_RX_FIFO0                  0x00000000UL
#define CAN_FILTERMODE_IDMASK          0x00000000UL
#define CAN_FILTERMODE_IDLIST          0x00000001UL
#define CAN_FILTERSCALE_16BIT          0x00000000UL
#define CAN_FILTER_FIFO0               0x00000000UL
#define CAN_FILTER_DISABLE             0x00000000UL
#define CAN_FILTER_ENABLE              0x00000001UL
#define CAN_MODE_NORMAL                0x00000000UL
#define CAN_SJW_1TQ                    0x00000000UL
#define CAN_BS1_6TQ                    0x00000005UL
#define CAN_BS2_1TQ                    0x00000000UL

#define FLASH_TYPEERASE_SECTORS        0x00000000UL
#define FLASH_VOLTAGE_RANGE_3          0x00000002UL
#define FLASH_TYPEPROGRAM_WORD          0x00000002UL
#define FLASH_TYPEPROGRAM_HALFWORD      0x00000001UL
#define FLASH_LATENCY_5                0x00000005UL

#define GPIO_PIN_0                    0x0001U
#define GPIO_PIN_2                    0x0004U
#define GPIO_PIN_5                    0x0020U
#define GPIO_PIN_6                    0x0040U
#define GPIO_PIN_11                   0x0800U
#define GPIO_PIN_12                   0x1000U
#define GPIO_PIN_SET                   1U
#define GPIO_PIN_RESET                 0U
#define GPIO_MODE_AF_PP                0x00000002UL
#define GPIO_MODE_OUTPUT_PP            0x00000001UL
#define GPIO_NOPULL                    0x00000000UL
#define GPIO_PULLUP                    0x00000001UL
#define GPIO_SPEED_FREQ_LOW            0x00000000UL
#define GPIO_SPEED_FREQ_VERY_HIGH      0x00000003UL
#define GPIO_AF9_CAN1                  9U
#define GPIO_AF9_CAN2                  9U

#define IWDG_PRESCALER_32              2U
#define NVIC_PRIORITYGROUP_4           0x00000003UL

#define RCC_OSCILLATORTYPE_HSE         0x00000001UL
#define RCC_HSE_ON                     0x00010000UL
#define RCC_PLL_ON                     0x00000001UL
#define RCC_PLLSOURCE_HSE              0x00400000UL
#define RCC_PLLP_DIV2                  0x00000000UL
#define RCC_CLOCKTYPE_SYSCLK           0x00000001UL
#define RCC_CLOCKTYPE_HCLK             0x00000002UL
#define RCC_CLOCKTYPE_PCLK1            0x00000004UL
#define RCC_CLOCKTYPE_PCLK2            0x00000008UL
#define RCC_SYSCLKSOURCE_PLLCLK        0x00000002UL
#define RCC_SYSCLK_DIV1                0x00000000UL
#define RCC_HCLK_DIV4                  0x0000A000UL
#define RCC_HCLK_DIV2                  0x00000800UL
#define PWR_REGULATOR_VOLTAGE_SCALE1   0x0000C000UL

#define CAN1_RX0_IRQn                  20
#define CAN2_RX0_IRQn                  64

/* ---------- 外设实例（地址仅为可比较的哨兵） ---------- */
/* 与真实器件头/CMSIS 对齐：GD32/STM32 上电后 bxCAN 处于 SLEEP，
   HAL_CAN_MspInit() 末尾需 CLEAR_BIT(MCR, CAN_MCR_SLEEP) 才能退出睡眠态。 */
#define CLEAR_BIT(REG, BIT)            ((REG) &= ~(BIT))
#define CAN_MCR_SLEEP                  0x00000002UL
typedef struct {
    uint32_t MCR, MSR, ESR, BTR, IER, TSR;
    uint32_t FMR, FM1R, FS1R, FFA1R, FA1R;
    struct { uint32_t FR1, FR2; } sFilterRegister[28];
} CAN_TypeDef;
typedef struct { uint32_t dummy; } GPIO_TypeDef;
typedef struct { uint32_t dummy; } IWDG_TypeDef;
extern CAN_TypeDef   g_can1, g_can2;
extern GPIO_TypeDef  g_gpioa, g_gpiob, g_gpioc, g_gpioe;
extern IWDG_TypeDef g_iwdg;
#define CAN1   (&g_can1)
#define CAN2   (&g_can2)
#define GPIOA  (&g_gpioa)
#define GPIOB  (&g_gpiob)
#define GPIOC  (&g_gpioc)
#define GPIOE  (&g_gpioe)
#define IWDG   (&g_iwdg)

typedef struct {
    volatile uint32_t CTRL, LOAD, VAL;
} SysTick_Type;
typedef struct {
    volatile uint32_t ICER[8], ICPR[8];
} NVIC_Type;
typedef struct {
    volatile uint32_t VTOR;
} SCB_Type;
extern SysTick_Type g_systick;
extern NVIC_Type   g_nvic;
extern SCB_Type    g_scb;
#define SysTick (&g_systick)
#define NVIC    (&g_nvic)
#define SCB     (&g_scb)

/* ---------- 初始化结构体 ---------- */
typedef struct {
    uint32_t Prescaler, Mode, SyncJumpWidth, TimeSeg1, TimeSeg2;
    uint32_t TimeTriggeredMode, AutoBusOff, AutoWakeUp;
    uint32_t AutoRetransmission, ReceiveFifoLocked, TransmitFifoPriority;
} CAN_InitTypeDef;
typedef struct {
    CAN_TypeDef    *Instance;
    CAN_InitTypeDef Init;
    uint32_t        State;
} CAN_HandleTypeDef;
typedef struct {
    uint32_t StdId, IDE, RTR, DLC;
} CAN_TxHeaderTypeDef;
typedef struct {
    uint32_t StdId, IDE, RTR, DLC;
} CAN_RxHeaderTypeDef;
typedef struct {
    uint32_t FilterIdHigh, FilterIdLow, FilterMaskIdHigh, FilterMaskIdLow;
    uint32_t FilterFIFOAssignment, FilterBank, FilterMode, FilterScale;
    uint32_t FilterActivation, SlaveStartFilterBank;
} CAN_FilterTypeDef;
typedef struct {
    uint32_t TypeErase, Sector, NbSectors, VoltageRange;
} FLASH_EraseInitTypeDef;
typedef struct {
    uint32_t Pin, Mode, Pull, Speed, Alternate;
} GPIO_InitTypeDef;
typedef struct {
    uint32_t Prescaler, Reload;
} IWDG_InitTypeDef;
typedef struct {
    IWDG_TypeDef  *Instance;
    IWDG_InitTypeDef Init;
} IWDG_HandleTypeDef;
typedef struct {
    uint32_t PLLState, PLLSource, PLLM, PLLN, PLLP, PLLQ;
} RCC_PLLInitTypeDef;
typedef struct {
    uint32_t OscillatorType, HSEState;
    RCC_PLLInitTypeDef PLL;
} RCC_OscInitTypeDef;
typedef struct {
    uint32_t ClockType, SYSCLKSource, AHBCLKDivider, APB1CLKDivider, APB2CLKDivider;
} RCC_ClkInitTypeDef;

/* ---------- 内联/寄存器宏 ---------- */
#define __enable_irq()             do { } while (0)
#define __disable_irq()           do { } while (0)
#define __set_MSP(x)               do { (void)(x); } while (0)
#define __HAL_RCC_PWR_CLK_ENABLE()       do { } while (0)
#define __HAL_RCC_CAN1_CLK_ENABLE()      do { } while (0)
#define __HAL_RCC_CAN2_CLK_ENABLE()      do { } while (0)
#define __HAL_RCC_CAN2_CLK_DISABLE()     do { } while (0)
#define __HAL_RCC_GPIOA_CLK_ENABLE()     do { } while (0)
#define __HAL_RCC_GPIOB_CLK_ENABLE()     do { } while (0)
#define __HAL_RCC_GPIOC_CLK_ENABLE()     do { } while (0)
#define __HAL_RCC_GPIOE_CLK_ENABLE()      do { } while (0)
#define __HAL_PWR_VOLTAGESCALING_CONFIG(x) do { (void)(x); } while (0)
#define __HAL_FLASH_PREFETCH_BUFFER_ENABLE() do { } while (0)

/* ---------- HAL API ---------- */
uint32_t HAL_GetTick(void);
void     HAL_IncTick(void);
uint32_t HAL_Init(void);
uint32_t HAL_DeInit(void);
uint32_t HAL_GetREVID(void);
uint32_t HAL_RCC_GetPCLK1Freq(void);
uint32_t HAL_RCC_DeInit(void);
uint32_t HAL_RCC_OscConfig(RCC_OscInitTypeDef *s);
uint32_t HAL_RCC_ClockConfig(RCC_ClkInitTypeDef *s, uint32_t latency);
void     HAL_NVIC_SetPriority(uint32_t irqn, uint32_t preempt, uint32_t sub);
void     HAL_NVIC_EnableIRQ(uint32_t irqn);
void     HAL_NVIC_DisableIRQ(uint32_t irqn);
void     NVIC_SystemReset(void);

uint32_t HAL_CAN_Init(CAN_HandleTypeDef *h);
uint32_t HAL_CAN_DeInit(CAN_HandleTypeDef *h);
uint32_t HAL_CAN_ConfigFilter(CAN_HandleTypeDef *h, const CAN_FilterTypeDef *f);
uint32_t HAL_CAN_Start(CAN_HandleTypeDef *h);
uint32_t HAL_CAN_Stop(CAN_HandleTypeDef *h);
uint32_t HAL_CAN_ActivateNotification(CAN_HandleTypeDef *h, uint32_t it);
uint32_t HAL_CAN_DeactivateNotification(CAN_HandleTypeDef *h, uint32_t it);
uint32_t HAL_CAN_GetTxMailboxesFreeLevel(const CAN_HandleTypeDef *h);
uint32_t HAL_CAN_AddTxMessage(CAN_HandleTypeDef *h, const CAN_TxHeaderTypeDef *tx,
                              uint8_t *data, uint32_t *mailbox);
uint32_t HAL_CAN_GetRxMessage(CAN_HandleTypeDef *h, uint32_t fifo,
                              CAN_RxHeaderTypeDef *hdr, uint8_t *data);
void     HAL_CAN_IRQHandler(CAN_HandleTypeDef *h);
void     HAL_CAN_RxFifo0MsgPendingCallback(CAN_HandleTypeDef *h);

uint32_t HAL_FLASH_Unlock(void);
uint32_t HAL_FLASH_Lock(void);
uint32_t HAL_FLASH_Program(uint32_t type, uint32_t addr, uint64_t data);
uint32_t HAL_FLASHEx_Erase(FLASH_EraseInitTypeDef *e, uint32_t *sectorError);

void     HAL_GPIO_Init(GPIO_TypeDef *port, const GPIO_InitTypeDef *g);
void     HAL_GPIO_DeInit(GPIO_TypeDef *port, uint32_t pin);
void     HAL_GPIO_WritePin(GPIO_TypeDef *port, uint32_t pin, uint32_t state);
uint32_t HAL_IWDG_Init(IWDG_HandleTypeDef *h);
uint32_t HAL_IWDG_Refresh(IWDG_HandleTypeDef *h);

void     HAL_CAN_MspInit(CAN_HandleTypeDef *h);
void     HAL_CAN_MspDeInit(CAN_HandleTypeDef *h);

#ifdef __cplusplus
}
#endif

#endif /* PC_STUB_STM32F4XX_HAL_H */
