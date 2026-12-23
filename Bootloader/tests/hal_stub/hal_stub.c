/**
 * @file    hal_stub.c
 * @brief   PC 端 HAL 桩实现（tests 专用）
 * @note    Flash 相关桩直接读写由测试程序映射到 0x08000000 的 1 MB 内存，
 *          因此可以真实验证 bl_flash_read/write/erase 与 Node_ID 固化区读取。
 */
#include "stm32f4xx_hal.h"
#include <string.h>

/* ---------- 全局可观测状态 ---------- */
CAN_TypeDef   g_can1, g_can2;
GPIO_TypeDef  g_gpioa, g_gpiob, g_gpioc, g_gpioe;
IWDG_TypeDef  g_iwdg;
SysTick_Type  g_systick;
NVIC_Type     g_nvic;
SCB_Type      g_scb;

static uint32_t s_tick;
static uint32_t s_pclk1 = 42000000UL;

uint32_t stub_can_init_cnt;
uint32_t stub_can_last_prescaler, stub_can_last_bs1, stub_can_last_bs2, stub_can_last_sjw;
uint32_t stub_filter_cnt;
CAN_FilterTypeDef stub_filters[128];
uint32_t stub_erase_cnt, stub_erase_first, stub_erase_last, stub_erase_nb;
uint32_t stub_prog_cnt;
uint32_t stub_deinit_cnt;
uint32_t stub_rcc_deinit_cnt;
uint32_t stub_tx_cnt, stub_tx_id, stub_tx_dlc;
uint8_t  stub_tx_data[8];
uint32_t stub_gpio_init_cnt;
uint32_t stub_gpio_write_cnt, stub_gpio_last_pin, stub_gpio_last_state;
uint32_t stub_nvic_enabled[2];

typedef struct {
    int                 pending;
    CAN_HandleTypeDef    *h;
    CAN_RxHeaderTypeDef  hdr;
    uint8_t              data[8];
} stubRx_t;
static stubRx_t s_rx;

void stub_set_pclk1(uint32_t hz) { s_pclk1 = hz; }
void stub_tick(uint32_t n)     { s_tick += n; }

void stub_reset(void)
{
    stub_can_init_cnt = 0U;
    stub_filter_cnt  = 0U;
    stub_erase_cnt   = 0U;
    stub_prog_cnt    = 0U;
    stub_deinit_cnt  = 0U;
    stub_rcc_deinit_cnt = 0U;
    stub_tx_cnt      = 0U;
    stub_gpio_init_cnt = 0U;
    stub_gpio_write_cnt = 0U;
    stub_gpio_last_pin = 0U;
    stub_gpio_last_state = 0U;
    memset(stub_filters, 0, sizeof(stub_filters));
    memset(&s_rx, 0, sizeof(s_rx));
}

void stub_can_inject(CAN_HandleTypeDef *h, uint32_t id, uint8_t dlc, const uint8_t *data)
{
    memset(&s_rx, 0, sizeof(s_rx));
    s_rx.pending = 1;
    s_rx.h       = h;
    s_rx.hdr.StdId = id;
    s_rx.hdr.IDE   = CAN_ID_STD;
    s_rx.hdr.RTR   = CAN_RTR_DATA;
    s_rx.hdr.DLC   = dlc;
    if ((data != NULL) && (dlc <= 8U)) {
        memcpy(s_rx.data, data, dlc);
    }
}

/* ---------- 基础 ---------- */
uint32_t HAL_GetTick(void)  { return s_tick; }
void     HAL_IncTick(void)  { s_tick++; }
uint32_t HAL_Init(void)     { return HAL_OK; }
uint32_t HAL_DeInit(void)   { return HAL_OK; }
uint32_t HAL_RCC_DeInit(void) { stub_rcc_deinit_cnt++; return HAL_OK; }
uint32_t HAL_GetREVID(void) { return 0x1001U; }
uint32_t HAL_RCC_GetPCLK1Freq(void) { return s_pclk1; }
uint32_t HAL_RCC_OscConfig(RCC_OscInitTypeDef *s) { (void)s; return HAL_OK; }
uint32_t HAL_RCC_ClockConfig(RCC_ClkInitTypeDef *s, uint32_t latency)
{ (void)s; (void)latency; return HAL_OK; }
void HAL_NVIC_SetPriority(uint32_t irqn, uint32_t p, uint32_t sub)
{ (void)irqn; (void)p; (void)sub; }
void HAL_NVIC_EnableIRQ(uint32_t irqn)
{
    if (irqn == (uint32_t)CAN1_RX0_IRQn) { stub_nvic_enabled[0] = 1U; }
    if (irqn == (uint32_t)CAN2_RX0_IRQn) { stub_nvic_enabled[1] = 1U; }
}
void HAL_NVIC_DisableIRQ(uint32_t irqn)
{
    if (irqn == (uint32_t)CAN1_RX0_IRQn) { stub_nvic_enabled[0] = 0U; }
    if (irqn == (uint32_t)CAN2_RX0_IRQn) { stub_nvic_enabled[1] = 0U; }
}
void NVIC_SystemReset(void) { }

/* ---------- CAN ---------- */
uint32_t HAL_CAN_Init(CAN_HandleTypeDef *h)
{
    if (h == NULL) { return HAL_ERROR; }
    stub_can_init_cnt++;
    stub_can_last_prescaler = h->Init.Prescaler;
    stub_can_last_bs1       = h->Init.TimeSeg1;
    stub_can_last_bs2       = h->Init.TimeSeg2;
    stub_can_last_sjw       = h->Init.SyncJumpWidth;
    h->State = HAL_CAN_STATE_READY;
    HAL_CAN_MspInit(h);
    return HAL_OK;
}
uint32_t HAL_CAN_DeInit(CAN_HandleTypeDef *h)
{
    if (h == NULL) { return HAL_ERROR; }
    stub_deinit_cnt++;
    HAL_CAN_MspDeInit(h);
    h->State = HAL_CAN_STATE_RESET;
    return HAL_OK;
}
uint32_t HAL_CAN_ConfigFilter(CAN_HandleTypeDef *h, const CAN_FilterTypeDef *f)
{
    uint32_t bit;
    (void)h;
    if (f == NULL) { return HAL_ERROR; }
    if (stub_filter_cnt < 128U) {
        stub_filters[stub_filter_cnt] = *f;
    }
    stub_filter_cnt++;
    /* 复刻真实 HAL 对共享 CAN1 过滤器块的写入，供 bl_port_diag() 自检 */
    if (f->FilterBank < 28U) {
        bit = 1UL << f->FilterBank;
        g_can1.FMR |= 1UL;                       /* FINIT = 1 */
        g_can1.FMR = (g_can1.FMR & ~0x3F00UL) |
                     ((f->SlaveStartFilterBank << 8U) & 0x3F00UL);
        g_can1.FA1R &= ~bit;
        if (f->FilterScale == CAN_FILTERSCALE_16BIT) {
            g_can1.FS1R &= ~bit;
            g_can1.sFilterRegister[f->FilterBank].FR1 =
                ((f->FilterMaskIdLow & 0xFFFFU) << 16U) | (f->FilterIdLow & 0xFFFFU);
            g_can1.sFilterRegister[f->FilterBank].FR2 =
                ((f->FilterMaskIdHigh & 0xFFFFU) << 16U) | (f->FilterIdHigh & 0xFFFFU);
        }
        if (f->FilterMode == CAN_FILTERMODE_IDLIST) { g_can1.FM1R |= bit; }
        else                                      { g_can1.FM1R &= ~bit; }
        if (f->FilterFIFOAssignment == CAN_FILTER_FIFO0) { g_can1.FFA1R &= ~bit; }
        else                                            { g_can1.FFA1R |= bit; }
        if (f->FilterActivation == CAN_FILTER_ENABLE)    { g_can1.FA1R |= bit; }
        g_can1.FMR &= ~1UL;                      /* FINIT = 0 */
    }
    return HAL_OK;
}
uint32_t HAL_CAN_Start(CAN_HandleTypeDef *h)
{ if (h == NULL) { return HAL_ERROR; } h->State = HAL_CAN_STATE_LISTENING; return HAL_OK; }
uint32_t HAL_CAN_Stop(CAN_HandleTypeDef *h)
{ if (h == NULL) { return HAL_ERROR; } h->State = HAL_CAN_STATE_READY; return HAL_OK; }
uint32_t HAL_CAN_ActivateNotification(CAN_HandleTypeDef *h, uint32_t it)
{ (void)h; (void)it; return HAL_OK; }
uint32_t HAL_CAN_DeactivateNotification(CAN_HandleTypeDef *h, uint32_t it)
{ (void)h; (void)it; return HAL_OK; }
uint32_t HAL_CAN_GetTxMailboxesFreeLevel(const CAN_HandleTypeDef *h)
{ (void)h; return 3U; }
uint32_t HAL_CAN_AddTxMessage(CAN_HandleTypeDef *h, const CAN_TxHeaderTypeDef *tx,
                              uint8_t *data, uint32_t *mailbox)
{
    (void)h;
    if ((tx == NULL) || (data == NULL)) { return HAL_ERROR; }
    stub_tx_cnt++;
    stub_tx_id  = tx->StdId;
    stub_tx_dlc = tx->DLC;
    memset(stub_tx_data, 0, sizeof(stub_tx_data));
    if (tx->DLC <= 8U) { memcpy(stub_tx_data, data, tx->DLC); }
    if (mailbox != NULL) { *mailbox = 0U; }
    return HAL_OK;
}
uint32_t HAL_CAN_GetRxMessage(CAN_HandleTypeDef *h, uint32_t fifo,
                              CAN_RxHeaderTypeDef *hdr, uint8_t *data)
{
    (void)h; (void)fifo;
    if (!s_rx.pending) { return HAL_ERROR; }
    s_rx.pending = 0;
    if (hdr != NULL) { *hdr = s_rx.hdr; }
    if (data != NULL) { memcpy(data, s_rx.data, 8U); }
    return HAL_OK;
}
void HAL_CAN_IRQHandler(CAN_HandleTypeDef *h)
{
    if (s_rx.pending && (s_rx.h == h)) {
        HAL_CAN_RxFifo0MsgPendingCallback(h);
    }
}

/* ---------- Flash ---------- */
uint32_t HAL_FLASH_Unlock(void) { return HAL_OK; }
uint32_t HAL_FLASH_Lock(void)    { return HAL_OK; }
uint32_t HAL_FLASH_Program(uint32_t type, uint32_t addr, uint64_t data)
{
    volatile uint32_t *p = (volatile uint32_t *)(uintptr_t)addr;
    if (type == FLASH_TYPEPROGRAM_WORD) {
        *p = (uint32_t)data;
    } else {
        *((volatile uint16_t *)(uintptr_t)addr) = (uint16_t)data;
    }
    stub_prog_cnt++;
    return HAL_OK;
}
uint32_t HAL_FLASHEx_Erase(FLASH_EraseInitTypeDef *e, uint32_t *sectorError)
{
    /* F407 扇区表：S0~S3 16 KB、S4 64 KB、S5~S11 128 KB */
    static const uint32_t secBase[12] = {
        0x08000000UL, 0x08004000UL, 0x08008000UL, 0x0800C000UL,
        0x08010000UL, 0x08020000UL, 0x08040000UL, 0x08060000UL,
        0x08080000UL, 0x080A0000UL, 0x080C0000UL, 0x080E0000UL
    };
    static const uint32_t secSize[12] = {
        0x4000UL, 0x4000UL, 0x4000UL, 0x4000UL, 0x10000UL,
        0x20000UL, 0x20000UL, 0x20000UL, 0x20000UL, 0x20000UL,
        0x20000UL, 0x20000UL
    };
    /* 与真实 HAL 一致：e.Sector 是 FLASH_SECTOR_n（= n），不再 >> 3。
       旧桩按 n<<3 反推，掩盖了 port 层把 n<<3 当扇区号的真机 bug。 */
    uint32_t first = e->Sector;
    uint32_t i;

    if ((first >= 12U) || ((first + e->NbSectors) > 12U)) {
        if (sectorError != NULL) { *sectorError = e->Sector; }
        return HAL_ERROR;
    }
    for (i = 0U; i < e->NbSectors; i++) {
        memset((void *)(uintptr_t)secBase[first + i], 0xFF, secSize[first + i]);
    }
    stub_erase_cnt++;
    stub_erase_first = first;
    stub_erase_last  = first + e->NbSectors - 1U;
    stub_erase_nb    = e->NbSectors;
    if (sectorError != NULL) { *sectorError = 0xFFFFFFFFUL; }
    return HAL_OK;
}

/* ---------- GPIO / IWDG ---------- */
void HAL_GPIO_Init(GPIO_TypeDef *port, const GPIO_InitTypeDef *g)
{ (void)port; (void)g; stub_gpio_init_cnt++; }
void HAL_GPIO_DeInit(GPIO_TypeDef *port, uint32_t pin)
{ (void)port; (void)pin; }
void HAL_GPIO_WritePin(GPIO_TypeDef *port, uint32_t pin, uint32_t state)
{
    (void)port;
    stub_gpio_write_cnt++;
    stub_gpio_last_pin   = pin;
    stub_gpio_last_state = state;
}
uint32_t HAL_IWDG_Init(IWDG_HandleTypeDef *h)    { (void)h; return HAL_OK; }
uint32_t HAL_IWDG_Refresh(IWDG_HandleTypeDef *h) { (void)h; return HAL_OK; }
