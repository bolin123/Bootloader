/**
 * @file    bl_port.c
 * @brief   STM32F407VGT6 移植层 —— bl_port.h 25 个接口落到 HAL
 * @version v1.3 / ABI 0x0103
 *
 * @note    分层约定（方案 2.2）：
 *          - 本文件属于 port/f407vg/，是唯一包含芯片寄存器/HAL 调用的地方；
 *          - hcan1/hcan2 句柄、MSP 初始化、时钟/引脚配置由 sdk/ 的 CubeMX 生成；
 *            CAN 位时间必须与 bl_config.h 的 I-02 参数一致：
 *            Prescaler=21, BS1=CAN_BS1_6TQ, BS2=CAN_BS2_1TQ, SJW=CAN_SJW_1TQ；
 *          - 分区/扇区查询复用 bl_flash_map.c，不在本文件重复地址表。
 *
 * @note    I-04：通道绑定状态保存在本文件（s_activeCh）。上电后两路只收 0x09F，
 *          收到 0x01 的通道由应用层调用 bl_can_bind() 绑定，其余通道去初始化。
 */
#include <string.h>
#include "bl_port.h"
#include "bl_config.h"
#include "bl_flash_map.h"
#include "stm32f4xx_hal.h"

/* ==========================================================================
 * 0. CubeMX 生成的句柄（sdk/ 提供）
 * ========================================================================== */
extern CAN_HandleTypeDef hcan1;
#if (BL_CAN_CHANNEL_CNT > 1U)
extern CAN_HandleTypeDef hcan2;
#endif

/* 是否启用 IWDG（CubeMX 未生成 hiwdg 时保持 0，避免未定义符号） */
#ifndef BL_PORT_USE_IWDG
#define BL_PORT_USE_IWDG        0
#endif
#if (BL_PORT_USE_IWDG != 0)
extern IWDG_HandleTypeDef hiwdg;
#endif

/* ==========================================================================
 * 1. 内部常量与状态
 * ========================================================================== */
#define BL_CAN_RX_FIFO_DEPTH       64U    /* 每通道环形缓冲帧数，> 8 帧/块 + 控制帧余量 */
#define BL_CAN_FILTER_ID_MAX       8U     /* 单通道最多配置的 ID 数（实际绑定只需 3 个） */
#define BL_CAN_FILTER_BANK_PER_CH  14U    /* CAN1: bank 0~13, CAN2: bank 14~27 */
#define BL_CAN_TX_TIMEOUT_MS       10U

typedef struct {
    uint32_t magic;
    uint8_t  nodeId;
    uint8_t  reserved[3];
} blNodeCfg_t;

/* 与 bl_config.h 的 BL_NODE_ID_CFG_SIZE / 分散加载保留区必须一致 */
typedef char bl_node_cfg_size_check[(sizeof(blNodeCfg_t) == BL_NODE_ID_CFG_SIZE) ? 1 : -1];

static blCanFrame_t  s_rxFifo[BL_CAN_CHANNEL_CNT][BL_CAN_RX_FIFO_DEPTH];
static volatile uint16_t s_rxHead[BL_CAN_CHANNEL_CNT];
static volatile uint16_t s_rxTail[BL_CAN_CHANNEL_CNT];

static uint32_t      s_filterIds[BL_CAN_CHANNEL_CNT][BL_CAN_FILTER_ID_MAX];
static uint8_t       s_filterCnt[BL_CAN_CHANNEL_CNT];
static blCanCh_t     s_activeCh = BL_CAN_CH_NONE;
static bool          s_opened   = false;
static uint32_t      s_lastFlashError;   /* 最近一次擦除失败的扇区编码，调试用 */

/* ==========================================================================
 * 2. 内部辅助函数
 * ========================================================================== */
static bool port_ch_valid(blCanCh_t ch)
{
    return ((uint32_t)ch < (uint32_t)BL_CAN_CHANNEL_CNT);
}

static CAN_HandleTypeDef *port_can(blCanCh_t ch)
{
    if (ch == BL_CAN_CH1) {
        return &hcan1;
    }
#if (BL_CAN_CHANNEL_CNT > 1U)
    if (ch == BL_CAN_CH2) {
        return &hcan2;
    }
#endif
    return NULL;
}

static uint32_t port_filter_bank_base(blCanCh_t ch)
{
    return (ch == BL_CAN_CH1) ? 0U : (uint32_t)BL_CAN2_FILTER_BANK_START;
}

static const blNodeCfg_t *port_node_cfg(void)
{
    return (const blNodeCfg_t *)(uintptr_t)BL_NODE_ID_ADDR;
}

/** 地址 + 长度是否完整落在片内 Flash */
static bool port_addr_valid(uint32_t addr, uint32_t len)
{
    if ((len == 0U) || (addr < BL_CHIP_FLASH_BASE)) {
        return false;
    }
    if ((addr - BL_CHIP_FLASH_BASE) >= BL_CHIP_FLASH_SIZE) {
        return false;
    }
    if (len > ((BL_CHIP_FLASH_BASE + BL_CHIP_FLASH_SIZE) - addr)) {
        return false;
    }
    return (bl_flash_sector_of(addr + len - 1U) != NULL);
}

/* --- CAN 接收环形缓冲：中断写 head，主循环写 tail，单生产者单消费者 --- */
static void port_rx_reset(blCanCh_t ch)
{
    s_rxHead[ch] = 0U;
    s_rxTail[ch] = 0U;
}

static void port_rx_push(blCanCh_t ch, const blCanFrame_t *frame)
{
    uint16_t head = s_rxHead[ch];
    uint16_t next = (uint16_t)((head + 1U) % BL_CAN_RX_FIFO_DEPTH);

    if (next == s_rxTail[ch]) {
        return;   /* 满则丢帧；由应用层 Seq + 超时重传兜底 */
    }
    s_rxFifo[ch][head] = *frame;
    s_rxHead[ch] = next;
}

static bool port_rx_pop(blCanCh_t ch, blCanFrame_t *frame)
{
    uint16_t tail = s_rxTail[ch];

    if (tail == s_rxHead[ch]) {
        return false;
    }
    *frame = s_rxFifo[ch][tail];
    s_rxTail[ch] = (uint16_t)((tail + 1U) % BL_CAN_RX_FIFO_DEPTH);
    return true;
}

/** 停用指定通道的所有过滤器 bank（配置新过滤器前必做） */
static blStatus_t port_filter_disable_all(blCanCh_t ch)
{
    CAN_HandleTypeDef *h = port_can(ch);
    CAN_FilterTypeDef  f;
    uint32_t base = port_filter_bank_base(ch);
    uint32_t i;

    if (h == NULL) {
        return BL_ERR_PARAM;
    }
    memset(&f, 0, sizeof(f));
    f.FilterMode           = CAN_FILTERMODE_IDMASK;
    f.FilterScale          = CAN_FILTERSCALE_16BIT;
    f.FilterFIFOAssignment = CAN_FILTER_FIFO0;
    f.SlaveStartFilterBank = BL_CAN2_FILTER_BANK_START;
    f.FilterActivation     = CAN_FILTER_DISABLE;

    for (i = 0U; i < BL_CAN_FILTER_BANK_PER_CH; i++) {
        f.FilterBank = base + i;
        if (HAL_CAN_ConfigFilter(h, &f) != HAL_OK) {
            return BL_ERR_CAN;
        }
    }
    return BL_OK;
}

/**
 * 16-bit IDLIST 模式配置过滤器：每 bank 可放 4 个 11-bit 标准 ID，
 * STDID[10:0] 位于每个 16 位寄存器的 bit15~bit5（IDE=0, RTR=0），故左移 5。
 * 未用槽位重复最后一个 ID，避免 IDLIST 空隙匹配到 ID=0 的帧。
 */
static blStatus_t port_filter_apply(blCanCh_t ch, const uint32_t *ids, uint8_t n)
{
    CAN_HandleTypeDef *h = port_can(ch);
    CAN_FilterTypeDef  f;
    uint32_t base, banks, i, k, idx, id, slot[4];

    if ((h == NULL) || (ids == NULL) || (n == 0U) ||
        ((uint32_t)n > BL_CAN_FILTER_ID_MAX)) {
        return BL_ERR_PARAM;
    }
    banks = ((uint32_t)n + 3U) / 4U;
    if (banks > BL_CAN_FILTER_BANK_PER_CH) {
        return BL_ERR_UNSUPPORTED;
    }
    if (port_filter_disable_all(ch) != BL_OK) {
        return BL_ERR_CAN;
    }
    base = port_filter_bank_base(ch);

    for (i = 0U; i < banks; i++) {
        for (k = 0U; k < 4U; k++) {
            idx = i * 4U + k;
            id  = (idx < (uint32_t)n) ? ids[idx] : ids[(uint32_t)n - 1U];
            if (id > 0x7FFU) {
                return BL_ERR_PARAM;
            }
            slot[k] = (id << 5U) & 0xFFFFU;
        }
        memset(&f, 0, sizeof(f));
        f.FilterMode           = CAN_FILTERMODE_IDLIST;
        f.FilterScale          = CAN_FILTERSCALE_16BIT;
        f.FilterIdHigh         = (uint16_t)slot[0];
        f.FilterIdLow          = (uint16_t)slot[1];
        f.FilterMaskIdHigh     = (uint16_t)slot[2];  /* IDLIST 下为第 3 个 ID */
        f.FilterMaskIdLow      = (uint16_t)slot[3];  /* IDLIST 下为第 4 个 ID */
        f.FilterFIFOAssignment = CAN_FILTER_FIFO0;
        f.FilterBank           = base + i;
        f.SlaveStartFilterBank = BL_CAN2_FILTER_BANK_START;
        f.FilterActivation     = CAN_FILTER_ENABLE;
        if (HAL_CAN_ConfigFilter(h, &f) != HAL_OK) {
            return BL_ERR_CAN;
        }
    }

    for (i = 0U; i < (uint32_t)n; i++) {
        s_filterIds[ch][i] = ids[i];
    }
    s_filterCnt[ch] = n;
    return BL_OK;
}

/**
 * 让 CAN 进入初始化(INRQ)模式，之后再改写过滤器寄存器。
 *
 * GD32F407 的 bxCAN 兼容实现要求过滤器组寄存器（FMR/FA1R/FS1R/FM1R/FRx）
 * 在 CAN 处于初始化模式时才可可靠写入；STM32F407 虽允许运行时改写，但先
 * Stop 再配置同样合法。因此所有 port_filter_apply() 调用点必须先经过本函数。
 *
 * 实测补充（GD32F407VGT6）：即便经过本函数回到 INRQ，运行期再改写过滤器
 * 寄存器仍可能不锁存。因此过滤器只在 bl_can_open_all() 的上电 INRQ 阶段
 * 配置一次，bind/busoff 路径不再调用 port_filter_apply()。
 *
 * 遗漏此步的现象：绑定后过滤器停留在「仅 0x09F」配置，广播帧能收、
 * PC2DEV(n) 单播帧（0x03/0x04/0x0B）全被硬件丢弃，设备静默。
 */
static blStatus_t port_can_enter_init(blCanCh_t ch)
{
    CAN_HandleTypeDef *h = port_can(ch);

    if (h == NULL) {
        return BL_ERR_PARAM;
    }
    HAL_CAN_DeactivateNotification(h, CAN_IT_RX_FIFO0_MSG_PENDING);
    if (h->State == HAL_CAN_STATE_LISTENING) {
        if (HAL_CAN_Stop(h) != HAL_OK) {
            return BL_ERR_CAN;
        }
    }
    return BL_OK;
}

/** 重启 CAN 通道并重新挂接 FIFO0 接收通知 */
static blStatus_t port_can_restart(blCanCh_t ch)
{
    CAN_HandleTypeDef *h = port_can(ch);

    if (h == NULL) {
        return BL_ERR_PARAM;
    }
    if (port_can_enter_init(ch) != BL_OK) {
        return BL_ERR_CAN;
    }
    if (HAL_CAN_Start(h) != HAL_OK) {
        return BL_ERR_CAN;
    }
    if (HAL_CAN_ActivateNotification(h, CAN_IT_RX_FIFO0_MSG_PENDING) != HAL_OK) {
        return BL_ERR_CAN;
    }
    return BL_OK;
}

/** 按扇区号范围擦除；e.Sector 用 HAL 的 FLASH_SECTOR_n 编码（= n，0~11） */
static blStatus_t port_flash_erase_sectors(uint8_t first, uint8_t count)
{
    FLASH_EraseInitTypeDef e;
    uint32_t sectorError = 0U;

    memset(&e, 0, sizeof(e));
    e.TypeErase    = FLASH_TYPEERASE_SECTORS;
    e.Sector       = BL_FLASH_SECTOR_CODE(first);
    e.NbSectors    = count;
    e.VoltageRange = FLASH_VOLTAGE_RANGE_3;   /* 2.7~3.6 V, x32 word 编程可用 */

    if (HAL_FLASH_Unlock() != HAL_OK) {
        return BL_ERR_FLASH;
    }
    if (HAL_FLASHEx_Erase(&e, &sectorError) != HAL_OK) {
        s_lastFlashError = sectorError;
        HAL_FLASH_Lock();
        return BL_ERR_FLASH;
    }
    HAL_FLASH_Lock();
    return BL_OK;
}

/* ==========================================================================
 * 3. ABI
 * ========================================================================== */
uint32_t bl_port_abi_version(void)
{
    return BL_PORT_ABI_VERSION;
}

/** 诊断快照的小端写入（避免为诊断引入 bl_image.h 依赖） */
static void port_diag_put_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8U);
    p[2] = (uint8_t)(v >> 16U);
    p[3] = (uint8_t)(v >> 24U);
}

void bl_port_diag(uint8_t *out)
{
    uint32_t fmr;

    if (out == NULL) {
        return;
    }
    memset(out, 0, BL_PORT_DIAG_LEN);
    port_diag_put_u32(&out[0],  BL_BUILD_TAG);
    port_diag_put_u32(&out[4],  BL_PORT_ABI_VERSION);
    out[6] = bl_sys_get_node_id();
    out[7] = (s_activeCh == BL_CAN_CH_NONE) ? 0xFFU : (uint8_t)s_activeCh;
    port_diag_put_u32(&out[8],  CAN1->FA1R);
    port_diag_put_u32(&out[12], CAN1->FM1R);
    port_diag_put_u32(&out[16], CAN1->FS1R);
    port_diag_put_u32(&out[20], CAN1->sFilterRegister[0].FR1);
    port_diag_put_u32(&out[24], CAN1->sFilterRegister[0].FR2);
    fmr    = CAN1->FMR & 0xFFFFU;
    out[28] = (uint8_t)fmr;
    out[29] = (uint8_t)(fmr >> 8U);
}

/* ==========================================================================
 * 4. Flash 接口（6 个）
 * ========================================================================== */
blStatus_t bl_flash_read(uint32_t addr, uint8_t *buf, uint32_t len)
{
    if ((buf == NULL) || !port_addr_valid(addr, len)) {
        return BL_ERR_PARAM;
    }
    memcpy(buf, (const void *)(uintptr_t)addr, len);
    return BL_OK;
}

blStatus_t bl_flash_write(uint32_t addr, const uint8_t *buf, uint32_t len)
{
    uint32_t gran = bl_flash_prog_gran();
    uint32_t i, word;

    if ((buf == NULL) || !port_addr_valid(addr, len)) {
        return BL_ERR_PARAM;
    }
    if (((addr % gran) != 0U) || ((len % gran) != 0U)) {
        return BL_ERR_PARAM;
    }
    /* BOOT 分区受 Option Byte 写保护，运行期禁止写入 */
    if (bl_flash_partition_of(addr) == BL_PART_BOOT) {
        return BL_ERR_PARAM;
    }
    if (HAL_FLASH_Unlock() != HAL_OK) {
        return BL_ERR_FLASH;
    }

    for (i = 0U; i < len; i += gran) {
        /* 显式按小端组装，避免非对齐访问与严格别名问题 */
        word = (uint32_t)buf[i];
        if (gran >= 2U) {
            word |= ((uint32_t)buf[i + 1U] << 8U);
        }
        if (gran >= 4U) {
            word |= ((uint32_t)buf[i + 2U] << 16U);
            word |= ((uint32_t)buf[i + 3U] << 24U);
        }
        if (HAL_FLASH_Program((gran == 4U) ? FLASH_TYPEPROGRAM_WORD
                                           : FLASH_TYPEPROGRAM_HALFWORD,
                              addr + i, word) != HAL_OK) {
            HAL_FLASH_Lock();
            return BL_ERR_FLASH;
        }
    }
    HAL_FLASH_Lock();
    return BL_OK;
}

blStatus_t bl_flash_erase(uint32_t addr, uint32_t len)
{
    blErasePlan_t plan;

    if (bl_flash_make_erase_plan(addr, len, &plan) != BL_MAP_OK) {
        return BL_ERR_PARAM;
    }
    if (bl_flash_partition_of(addr) == BL_PART_BOOT) {
        return BL_ERR_PARAM;
    }
    return port_flash_erase_sectors(plan.first, plan.count);
}

blStatus_t bl_flash_erase_bank(uint32_t addr)
{
    blPartitionId_t id = bl_flash_partition_of(addr);
    const blPartition_t *p;
    blErasePlan_t plan;

    if (id == BL_PART_COUNT) {
        return BL_ERR_PARAM;
    }
    p = bl_flash_partition(id);
    if ((p == NULL) || (p->writable == 0U)) {
        return BL_ERR_PARAM;   /* BOOT 分区禁止擦除 */
    }
    if (bl_flash_make_erase_plan(p->base, p->size, &plan) != BL_MAP_OK) {
        return BL_ERR_PARAM;
    }
    return port_flash_erase_sectors(plan.first, plan.count);
}

uint32_t bl_flash_prog_gran(void)
{
    return (uint32_t)BL_CHIP_FLASH_PROG_GRAN;
}

uint32_t bl_flash_erase_gran(uint32_t addr)
{
    const blFlashSector_t *s = bl_flash_sector_of(addr);

    return (s != NULL) ? s->size : 0U;
}

/* ==========================================================================
 * 5. CAN 接口（10 个）
 * ========================================================================== */
uint8_t bl_can_channel_count(void)
{
    return (uint8_t)BL_CAN_CHANNEL_CNT;
}

blStatus_t bl_can_open_all(void)
{
    uint8_t  i;
    uint8_t  node = bl_sys_get_node_id();
    uint32_t ids[3];
    uint8_t  n;

    /* 上电初始化阶段（HAL_CAN_Init 留下的 INRQ 模式）一次性配好本机全部 ID：
       0x09F 广播 + PC2DEV(node) + DATA(node)。

       GD32F407 实测：CAN 进入 LISTENING 之后，即便先 Stop 回 INRQ 再改写
       FMR/FRx，过滤器寄存器也不会可靠锁存 —— 现象是绑定后 0x0A2 单播帧
       全部被硬件丢弃（0x03/0x04/0x0B 无任何应答），只有 0x09F 广播能收。
       因此把「配置过滤器」完全收敛到上电这一次，运行期不再触碰。

       I-04 的通道动态绑定不受影响：绑定前 bl_can_wait_terminate() 只认
       0x09F 上的 0x01；绑定后协议层 bl_can_is_for_me() 仍按 node 逐帧校验，
       IDLIST 中也只有本机 3 个 ID，不会误收其它节点帧。 */
    ids[0] = BL_ID_BROADCAST;
    if ((node >= 1U) && (node <= 8U)) {
        ids[1] = BL_ID_PC2DEV(node);
        ids[2] = BL_ID_DATA(node);
        n      = 3U;
    } else {
        /* 仅 BL_NODE_ID_FALLBACK_ENABLE=0 时可能走到：无有效 Node_ID，
           只放开广播等待 0x01，绑定会被 bl_can_bind() 拒绝。 */
        n = 1U;
    }

    /* 阶段 1：两路都先进 INRQ，再统一写过滤器。CAN1/CAN2 共用
       CAN1->FMR / FA1R / FRx 过滤器块：若先 Start CAN1 再去配 CAN2，
       CAN2 的 HAL_CAN_ConfigFilter 会在 CAN1 已 LISTENING 时反复翻转
       FINIT 与改写 CAN2SB，GD32F407 实测会扰乱已生效的 bank 0。 */
    for (i = 0U; i < (uint8_t)BL_CAN_CHANNEL_CNT; i++) {
        blCanCh_t ch = (blCanCh_t)i;

        port_rx_reset(ch);
        s_filterCnt[ch] = 0U;
        if (port_can_enter_init(ch) != BL_OK) {
            return BL_ERR_CAN;
        }
    }
    for (i = 0U; i < (uint8_t)BL_CAN_CHANNEL_CNT; i++) {
        if (port_filter_apply((blCanCh_t)i, ids, n) != BL_OK) {
            return BL_ERR_CAN;
        }
    }
    /* 阶段 2：过滤器全部写完后统一 Start；此后运行期不再触碰 FMR/FRx。 */
    for (i = 0U; i < (uint8_t)BL_CAN_CHANNEL_CNT; i++) {
        if (port_can_restart((blCanCh_t)i) != BL_OK) {
            return BL_ERR_CAN;
        }
    }
    s_activeCh = BL_CAN_CH_NONE;
    s_opened   = true;
    return BL_OK;
}

blStatus_t bl_can_poll(blCanCh_t *ch, blCanFrame_t *frame)
{
    uint8_t i;

    if (!s_opened) {
        return BL_ERR_NOT_INIT;
    }
    if ((ch == NULL) || (frame == NULL)) {
        return BL_ERR_PARAM;
    }
    /* 绑定后仅返回活动通道帧；绑定前轮询所有通道并回填通道号 */
    if (s_activeCh != BL_CAN_CH_NONE) {
        if (port_rx_pop(s_activeCh, frame)) {
            *ch = s_activeCh;
            return BL_OK;
        }
        return BL_ERR_NO_FRAME;
    }
    for (i = 0U; i < (uint8_t)BL_CAN_CHANNEL_CNT; i++) {
        if (port_rx_pop((blCanCh_t)i, frame)) {
            *ch = (blCanCh_t)i;
            return BL_OK;
        }
    }
    return BL_ERR_NO_FRAME;
}

blStatus_t bl_can_bind(blCanCh_t ch)
{
    uint8_t node;

    if (!s_opened) {
        return BL_ERR_NOT_INIT;
    }
    if (!port_ch_valid(ch)) {
        return BL_ERR_PARAM;
    }
    if (s_activeCh == ch) {
        return BL_OK;                    /* 幂等 */
    }
    if (s_activeCh != BL_CAN_CH_NONE) {
        return BL_ERR_PARAM;             /* 会话内不换通道 */
    }
    node = bl_sys_get_node_id();
    if ((node < 1U) || (node > 8U)) {
        return BL_ERR_PARAM;             /* Node_ID 未烧写或非法 */
    }
    /* 只做逻辑通道裁决，不物理关闭非活动通道、不再触碰过滤器。
       0x09F / PC2DEV(n) / DATA(n) 已由 bl_can_open_all() 在两路 INRQ 阶段
       一次性配置；CAN1/CAN2 共用 CAN1->FMR 过滤器块，旧实现在这里对
       非活动通道调 bl_can_deinit() → HAL_CAN_ConfigFilter 会在 CAN1 已
       LISTENING 时翻转 FINIT、改写共享寄存器，GD32F407 实测会扰乱 bank 0：
       现象正是「0x82 能发、0x03/0x04/0x0B 单播帧全被硬件丢弃」。
       两路保持 LISTENING 无副作用：bl_can_poll() 只取 s_activeCh 的帧，
       bl_can_is_for_me() 再按 node 逐帧校验。 */
    s_activeCh = ch;
    return BL_OK;
}

blCanCh_t bl_can_get_active(void)
{
    return s_activeCh;
}

blStatus_t bl_can_set_filter(blCanCh_t ch, const uint32_t *ids, uint8_t n)
{
    if (!port_ch_valid(ch)) {
        return BL_ERR_PARAM;
    }
    (void)ids;
    (void)n;
    /* GD32F407 上过滤器只允许在上电 INRQ 阶段由 bl_can_open_all() 配置一次。
       运行期调用本接口会经 HAL_CAN_ConfigFilter 翻转共享的 CAN1->FMR，
       实测会把已生效的 IDLIST 弄乱（绑定后单播帧全丢）。此处显式拒绝，
       避免任何调用点无意中重新引入该问题。 */
    return BL_ERR_UNSUPPORTED;
}

blStatus_t bl_can_send(uint32_t id, const uint8_t *data, uint8_t len)
{
    CAN_HandleTypeDef  *h;
    CAN_TxHeaderTypeDef tx;
    uint32_t mailbox, start;

    if (s_activeCh == BL_CAN_CH_NONE) {
        return BL_ERR_NOT_BOUND;
    }
    if ((data == NULL) || (id > 0x7FFU) || (len < 2U) || (len > 8U)) {
        return BL_ERR_PARAM;
    }
    h = port_can(s_activeCh);
    if (h == NULL) {
        return BL_ERR_CAN;
    }

    memset(&tx, 0, sizeof(tx));
    tx.StdId = id;
    tx.IDE   = CAN_ID_STD;
    tx.RTR   = CAN_RTR_DATA;
    tx.DLC   = len;

    start = bl_sys_ticks();
    while (HAL_CAN_GetTxMailboxesFreeLevel(h) == 0U) {
        if ((uint32_t)(bl_sys_ticks() - start) >= BL_CAN_TX_TIMEOUT_MS) {
            return BL_ERR_TIMEOUT;
        }
        bl_sys_feed_wdg();
    }
    /* HAL 的 pData 非 const，此处只读发送，强转安全 */
    if (HAL_CAN_AddTxMessage(h, &tx, (uint8_t *)data, &mailbox) != HAL_OK) {
        return BL_ERR_CAN;
    }
    /* GD32F407 实测：TSR.CODE/TME 在 TXRQ 置位后更新滞后，连续调用
       HAL_CAN_AddTxMessage 会重复选中同一邮箱，后续帧写入被硬件忽略
       （0x8E 五帧 / 0x83 两帧均只发出首帧，上位机因等不齐而静默）。
       等三个发送邮箱全部恢复空闲（本帧已真正发上总线）再返回，
       保证连发逐帧可达；超时只结束等待，帧已入邮箱故仍返回 BL_OK。 */
    start = bl_sys_ticks();
    while (HAL_CAN_GetTxMailboxesFreeLevel(h) < 3U) {
        if ((uint32_t)(bl_sys_ticks() - start) >= BL_CAN_TX_TIMEOUT_MS) {
            break;
        }
        bl_sys_feed_wdg();
    }
    return BL_OK;
}

blStatus_t bl_can_recv(blCanFrame_t *frame)
{
    if (!s_opened) {
        return BL_ERR_NOT_INIT;
    }
    if (s_activeCh == BL_CAN_CH_NONE) {
        return BL_ERR_NOT_BOUND;
    }
    if (frame == NULL) {
        return BL_ERR_PARAM;
    }
    return port_rx_pop(s_activeCh, frame) ? BL_OK : BL_ERR_NO_FRAME;
}

blStatus_t bl_can_deinit(blCanCh_t ch)
{
    CAN_HandleTypeDef *h;

    if (!port_ch_valid(ch)) {
        return BL_ERR_PARAM;
    }
    h = port_can(ch);
    if (h != NULL) {
        HAL_CAN_DeactivateNotification(h, CAN_IT_RX_FIFO0_MSG_PENDING);
        if (h->State == HAL_CAN_STATE_LISTENING) {
            (void)HAL_CAN_Stop(h);
        }
    }
    /* 不再清过滤器 bank：HAL_CAN_ConfigFilter 会写共享的 CAN1->FMR，
       运行期执行会扰乱活动通道已生效的 IDLIST。本函数只在跳转 APP /
       协议反初始化时调用，随后 HAL_DeInit()/NVIC_SystemReset() 会复位外设。 */
    port_rx_reset(ch);
    s_filterCnt[ch] = 0U;
    if (s_activeCh == ch) {
        s_activeCh = BL_CAN_CH_NONE;
    }
    return BL_OK;
}

blStatus_t bl_can_busoff_recover(blCanCh_t ch)
{
    CAN_HandleTypeDef *h = port_can(ch);

    if (!port_ch_valid(ch) || (h == NULL)) {
        return BL_ERR_PARAM;
    }
    /* 只做 Stop(INRQ) → Start 复位 CAN 状态机，不重写过滤器寄存器：
       上电时配好的 IDLIST 在 INRQ/Start 切换中保持不变，避免 GD32 上
       运行期 ConfigFilter 不锁存反而把已生效的过滤器弄乱。 */
    if (port_can_enter_init(ch) != BL_OK) {
        return BL_ERR_BUSOFF;
    }
    if (port_can_restart(ch) != BL_OK) {
        return BL_ERR_BUSOFF;
    }
    port_rx_reset(ch);
    return BL_OK;
}

/* ==========================================================================
 * 6. 系统接口（8 个）
 * ========================================================================== */
uint32_t bl_sys_ticks(void)
{
    return HAL_GetTick();
}

void bl_sys_delay_ms(uint32_t ms)
{
    uint32_t start = bl_sys_ticks();

    while ((uint32_t)(bl_sys_ticks() - start) < ms) {
        bl_sys_feed_wdg();
    }
}

void bl_sys_reboot(void)
{
    NVIC_SystemReset();
}

void bl_sys_irq_set(bool enable)
{
    if (enable) {
        __enable_irq();
    } else {
        __disable_irq();
    }
}

void bl_sys_feed_wdg(void)
{
#if (BL_PORT_USE_IWDG != 0)
    (void)HAL_IWDG_Refresh(&hiwdg);
#endif
}

bool bl_sys_is_valid_sp(uint32_t sp)
{
    return ((sp > BL_SRAM_BASE) && (sp <= BL_SRAM_TOP));
}

void bl_sys_jump_to_app(uint32_t addr)
{
    typedef void (*blAppEntry_t)(void);

    uint32_t sp = *(volatile uint32_t *)(uintptr_t)addr;
    uint32_t pc = *(volatile uint32_t *)(uintptr_t)(addr + 4U);
    blAppEntry_t entry;
    uint32_t i;

    /* 兜底校验：调用方 bl_core_jump() 已做，这里防止被误调用 */
    if (!bl_sys_is_valid_sp(sp) || ((pc & 1U) == 0U)) {
        return;
    }
    if (bl_flash_partition_of(pc - 1U) != BL_PART_APP) {
        return;
    }

    /* 跳转前把 RCC 复位到上电默认：SYSCLK=HSI 16 MHz、HSE/PLL 关闭、
       PLLCFGR 回默认值、SystemCoreClock=HSI_VALUE 并按 16 MHz 重配 SysTick。
       目的：APP 进入时 __HAL_RCC_GET_SYSCLK_SOURCE() != PLL，
       HAL_RCC_OscConfig() 会走「完整配置 PLL」分支（关 PLL -> 写 PLLCFGR ->
       开 PLL -> 等锁定），而不是「PLL 已是 SYSCLK，逐字段比对、任一字段不同
       即 HAL_ERROR」分支。于是 APP 的 PLLQ / PLLM / PLLN / 主频可以是任意
       CubeMX 生成值，BOOT 与 APP 时钟树彻底解耦，不再需要「PLLQ 必须对齐
       BL_BOARD_PLLQ」的隐式契约。
       顺序约束：
       1) bl_can_deinit() 必须在前，否则 RCC 复位关掉 CAN 时钟后无法反初始化；
       2) HAL_RCC_DeInit() 必须在 __disable_irq() / 关 SysTick 之前，因为它内部
          用 HAL_GetTick() 做超时轮询，此时 SysTick 中断仍开着、uwTick 正常递增。 */
    if (s_activeCh != BL_CAN_CH_NONE) {
        (void)bl_can_deinit(s_activeCh);
    }
    (void)HAL_RCC_DeInit();

    __disable_irq();

    /* 关 SysTick、清 NVIC 使能与挂起、外设反初始化 */
    SysTick->CTRL = 0U;
    SysTick->LOAD = 0U;
    SysTick->VAL  = 0U;
    for (i = 0U; i < (sizeof(NVIC->ICER) / sizeof(NVIC->ICER[0])); i++) {
        NVIC->ICER[i] = 0xFFFFFFFFUL;
        NVIC->ICPR[i] = 0xFFFFFFFFUL;
    }
    HAL_DeInit();

    SCB->VTOR = addr;          /* F407 支持 VTOR，addr 需 128 B 对齐（分区边界均满足） */
    __set_MSP(sp);

    /* 恢复全局中断：上面 __disable_irq() 置位 PRIMASK，PRIMASK 是内核寄存器，
       不随 MSP/VTOR 切换而复位，APP 的 SystemInit()/__main/HAL_Init() 都不会清它。
       若不在这里开中断，APP 会全程关中断运行 —— SysTick_Handler 不进、
       HAL_GetTick() 不涨、CAN 接收中断不响应，表现为「跳了但 APP 不跑」。
       必须在 __set_MSP(sp) 之后开，避免开中断瞬间仍用 Bootloader 的栈压栈。 */
    __enable_irq();

    entry = (blAppEntry_t)(uintptr_t)pc;
    entry();
}

uint8_t bl_sys_get_node_id(void)
{
    const blNodeCfg_t *cfg = port_node_cfg();

    if ((cfg->magic == BL_NODE_ID_MAGIC) &&
        (cfg->nodeId >= 1U) && (cfg->nodeId <= 8U)) {
        return cfg->nodeId;
    }
#if (BL_NODE_ID_FALLBACK_ENABLE != 0)
    /* 保留区被抹成 0xFF / magic 损坏 / nodeId 越界：回落默认 Node_ID。
       这是「永不失去握手与升级能力」的硬保证 —— 绝不返回 0，
       否则 bl_can_proto_init() 会失败，设备两路 CAN 都不监听而表现为软砖。 */
    return (uint8_t)BL_NODE_ID_DEFAULT;
#else
    return 0U;   /* 严格一机一包模式：未烧写则拒绝进升级态 */
#endif
}

/* ==========================================================================
 * 7. HAL 中断回调（覆盖 CubeMX 的 __weak 实现）
 * ========================================================================== */
void HAL_CAN_RxFifo0MsgPendingCallback(CAN_HandleTypeDef *hcan)
{
    CAN_RxHeaderTypeDef hdr;
    uint8_t data[8];
    blCanCh_t ch;
    blCanFrame_t frame;

    if (hcan == NULL) {
        return;
    }
    ch = (hcan->Instance == CAN1) ? BL_CAN_CH1 : BL_CAN_CH2;
    if (!port_ch_valid(ch)) {
        return;
    }
    if (HAL_CAN_GetRxMessage(hcan, CAN_RX_FIFO0, &hdr, data) != HAL_OK) {
        return;
    }
    if ((hdr.IDE != CAN_ID_STD) || (hdr.RTR != CAN_RTR_DATA) ||
        (hdr.DLC < 2U) || (hdr.DLC > 8U)) {
        return;   /* 扩展帧/遥控帧/非法 DLC 一律丢弃（协议 2.5.1） */
    }

    memset(&frame, 0, sizeof(frame));
    frame.id  = hdr.StdId;
    frame.dlc = hdr.DLC;
    memcpy(frame.data, data, 8U);
    port_rx_push(ch, &frame);
}
