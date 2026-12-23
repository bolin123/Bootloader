/**
 * @file    main.c
 * @brief   F407VG（GD32F407VGT6 实测板）Bootloader 入口 —— 时钟 / CAN 初始化后交给 bl_app
 * @version v1.1
 *
 * @note    启动链（方案 2.4）：
 *          Reset_Handler → SystemInit(VTOR=0x08000000) → main()
 *            → HAL_Init()         1 ms SysTick 时基，NVIC 优先级组 4
 *            → SystemClock_Config() 168 MHz / APB1 42 MHz（CAN 位时间基准）
 *            → MX_GPIO_Init() / MX_CAN1_Init() / MX_CAN2_Init()
 *            → [可选] MX_IWDG_Init()
 *            → bl_core_start()    不返回：1 s 拦截窗口 / 搬运 / 跳转 / 驻留
 *
 * @note    CAN 位时间必须严格等于 bl_config.h 的 I-02 定档（21/6/1/1），
 *          下面用编译期断言把 CubeMX 风格的字面量与配置宏锁死，防止漂移。
 */
#include "main.h"
#include "bl_core.h"
#include "bl_config.h"
#include "bl_indicator.h"

/* ---------------- 编译期一致性断言 ---------------- */
#define BL_MAIN_ASSERT(name, cond) typedef char bl_main_assert_##name[((cond) ? 1 : -1)]
BL_MAIN_ASSERT(can_prescaler, (BL_CAN_PRESCALER == 21U));
BL_MAIN_ASSERT(can_bs1,       (BL_CAN_BS1_TQ == 6U));
BL_MAIN_ASSERT(can_bs2,       (BL_CAN_BS2_TQ == 1U));
BL_MAIN_ASSERT(can_sjw,       (BL_CAN_SJW_TQ == 1U));
BL_MAIN_ASSERT(apb1,          (BL_CAN_APB1_CLK_HZ == 42000000UL));

/* ---------------- 全局句柄 ---------------- */
CAN_HandleTypeDef hcan1;
CAN_HandleTypeDef hcan2;
#if (BL_BOARD_USE_IWDG != 0)
IWDG_HandleTypeDef hiwdg;
#endif

/* ---------------- 私有函数声明 ---------------- */
static void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_CAN_Init(CAN_HandleTypeDef *hcan, CAN_TypeDef *instance);
#if (BL_BOARD_USE_IWDG != 0)
static void MX_IWDG_Init(void);
#endif

/**
 * @brief  程序入口
 * @retval 不返回（bl_core_start() 内为无限循环或跳转 APP）
 */
int main(void)
{
    HAL_Init();
    SystemClock_Config();
    MX_GPIO_Init();

    /* CAN2 是从 CAN1 的过滤器从机，必须先初始化 CAN1 再初始化 CAN2 */
    MX_CAN_Init(&hcan1, CAN1);
    MX_CAN_Init(&hcan2, CAN2);

#if (BL_BOARD_USE_IWDG != 0)
    MX_IWDG_Init();
#endif

    bl_core_start();

    /* 理论不可达；若 bl_core_start() 意外返回，复位重试而非静默死机 */
    for (;;) {
        bl_sys_feed_wdg();
    }
}

/**
 * @brief  系统时钟：HSE 8 MHz → PLL 168 MHz，APB1 /4 = 42 MHz，APB2 /2 = 84 MHz
 * @note   HAL_InitTick 依赖 SysTick；本配置使 HAL_GetTick() 为 1 ms，
 *         与 bl_sys_ticks() / bl_sys_delay_ms() 的时基契约一致。
 */
static void SystemClock_Config(void)
{
    RCC_OscInitTypeDef osc;
    RCC_ClkInitTypeDef clk;

    __HAL_RCC_PWR_CLK_ENABLE();
    __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

    osc.OscillatorType = RCC_OSCILLATORTYPE_HSE;
    osc.HSEState       = RCC_HSE_ON;
    osc.PLL.PLLState   = RCC_PLL_ON;
    osc.PLL.PLLSource  = RCC_PLLSOURCE_HSE;
    osc.PLL.PLLM       = BL_BOARD_PLLM;
    osc.PLL.PLLN       = BL_BOARD_PLLN;
    osc.PLL.PLLP       = RCC_PLLP_DIV2;
    osc.PLL.PLLQ       = BL_BOARD_PLLQ;
    if (HAL_RCC_OscConfig(&osc) != HAL_OK) {
        Error_Handler();
    }

    clk.ClockType      = (RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_HCLK |
                          RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2);
    clk.SYSCLKSource   = RCC_SYSCLKSOURCE_PLLCLK;
    clk.AHBCLKDivider  = RCC_SYSCLK_DIV1;
    clk.APB1CLKDivider = RCC_HCLK_DIV4;
    clk.APB2CLKDivider = RCC_HCLK_DIV2;
    if (HAL_RCC_ClockConfig(&clk, BL_BOARD_FLASH_LATENCY) != HAL_OK) {
        Error_Handler();
    }

    /* STM32F407 RevZ 及以上支持 ART Flash 预取，168 MHz 下必须开启。
       GD32F407 为零等待 Flash 且 DBGMCU_IDCODE 的 REV_ID / FLASH_ACR.PRFTEN 语义不同，
       不执行这段 ST 专有逻辑（BL_CHIP_IS_GD32 = 1 时编译期消除）。 */
#if (BL_CHIP_IS_GD32 == 0)
    if (HAL_GetREVID() >= 0x1001U) {
        __HAL_FLASH_PREFETCH_BUFFER_ENABLE();
    }
#endif

    /* 运行时复核：APB1 实际频率与 bl_config.h 基准一致，否则 CAN 波特率会偏 */
    if (HAL_RCC_GetPCLK1Freq() != BL_CAN_APB1_CLK_HZ) {
        Error_Handler();
    }
}

/** GPIO：CAN 引脚在 HAL_CAN_MspInit() 中初始化；此处仅初始化可选指示灯 */
static void MX_GPIO_Init(void)
{
    bl_indicator_init();   /* BL_USE_INDICATOR=0 时为空宏，不生成任何代码 */
}

/**
 * @brief  bxCAN 初始化：250 kbps、采样点 87.5%、正常模式
 * @note   AutoBusOff = ENABLE 由硬件 ABOM 自动脱离总线关闭状态；
 *         移植层仍保留 bl_can_busoff_recover() 供应用层显式恢复（bl_port.h §3）。
 *         AutoRetransmission = ENABLE 与协议的超时重传不冲突（仲裁丢失自动重发）。
 *         过滤器与 FIFO0 中断由 bl_can_open_all() / bl_can_bind() 配置，
 *         此处不预置任何过滤器，避免与 I-04 监听阶段冲突。
 */
static void MX_CAN_Init(CAN_HandleTypeDef *hcan, CAN_TypeDef *instance)
{
    hcan->Instance = instance;
    hcan->Init.Prescaler           = BL_CAN_PRESCALER;        /* 21 */
    hcan->Init.Mode                = CAN_MODE_NORMAL;
    hcan->Init.SyncJumpWidth       = CAN_SJW_1TQ;              /* 1 TQ */
    hcan->Init.TimeSeg1           = CAN_BS1_6TQ;              /* 6 TQ */
    hcan->Init.TimeSeg2           = CAN_BS2_1TQ;              /* 1 TQ */
    hcan->Init.TimeTriggeredMode   = DISABLE;
    hcan->Init.AutoBusOff          = ENABLE;
    hcan->Init.AutoWakeUp         = DISABLE;
    hcan->Init.AutoRetransmission = ENABLE;
    hcan->Init.ReceiveFifoLocked   = DISABLE;
    hcan->Init.TransmitFifoPriority = DISABLE;

    if (HAL_CAN_Init(hcan) != HAL_OK) {
        Error_Handler();
    }
}

#if (BL_BOARD_USE_IWDG != 0)
static void MX_IWDG_Init(void)
{
    hiwdg.Instance       = IWDG;
    hiwdg.Init.Prescaler = BL_BOARD_IWDG_PRESCALER;
    hiwdg.Init.Reload     = BL_BOARD_IWDG_RELOAD;
    if (HAL_IWDG_Init(&hiwdg) != HAL_OK) {
        Error_Handler();
    }
}
#endif

/** 时钟/初始化失败：BOOT 阶段无通信手段，直接复位重试 */
void Error_Handler(void)
{
    __disable_irq();
    NVIC_SystemReset();
    for (;;) {
    }
}

#ifdef USE_FULL_ASSERT
void assert_failed(uint8_t *file, uint32_t line)
{
    (void)file;
    (void)line;
    Error_Handler();
}
#endif /* USE_FULL_ASSERT */
