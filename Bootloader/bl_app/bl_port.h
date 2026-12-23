/**
 * @file    bl_port.h
 * @brief   通用 Bootloader 移植接口契约（应用层 bl_app/ 与移植层 port/<chip>/ 的唯一边界）
 * @version v1.4 / ABI 0x0104
 *
 * @note    【设计原则】D-02 / R-07
 *          - 应用层只声明、不实现本文件的接口，不硬编码任何芯片地址、寄存器、掩码；
 *          - 硬件差异全部由 port/<chip>/bl_port.c + bl_config.h 承担；
 *          - 本头文件不 include bl_config.h，避免应用层接触平台地址；编译期由 Keil 工程
 *            按目标芯片把 port/f407vg/ 或 port/f103rc/ 加入 Include Path。
 *          - 全部为普通 C 函数（无宏隐藏、无全局变量依赖），便于 PC 上 mock 与单元测试。
 *
 * @note    【调用上下文】除 bl_sys_feed_wdg() 外，所有接口只可在主循环/任务上下文调用，
 *          不允许在中断服务函数中调用；CAN 接收由移植层用 FIFO + 中断搬运到内部缓冲。
 *
 * @note    需 C99 或更高（使用 <stdint.h> / <stdbool.h>）。
 */
#ifndef BL_PORT_H
#define BL_PORT_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ==========================================================================
 * 0. ABI 与通用类型
 * ========================================================================== */
#define BL_PORT_ABI_VERSION        0x0105U   /* v1.5：新增 bl_port_diag() 诊断快照接口 */

/**
 * 可选功能总开关：升级 / 通信状态指示灯（默认关闭）。
 * 关闭时 bl_app 内的事件挂接、sdk 内的 GPIO 与 1 ms 节拍全部不编译，零代码零开销。
 * 开启：Keil Define 追加 BL_USE_INDICATOR=1，或改下面的默认值。
 * 所有层（bl_app / port / sdk）都包含本头，因此开关取值天然一致。
 */
#ifndef BL_USE_INDICATOR
#define BL_USE_INDICATOR           1
#endif

/** 移植层返回自身 ABI 版本，应用层启动时可与 BL_PORT_ABI_VERSION 比对 */
uint32_t bl_port_abi_version(void);

/**
 * 诊断快照（30 B），供 BL_CMD_DIAG / BL_CMD_DIAG_REPORT 读取，只在上位机
 * 显式请求时调用，纯寄存器读取、不改变 CAN 状态、不触碰过滤器。
 * 字段全部小端（u32 用 bl_put_u32le 语义手工组装）：
 *   [0..3]   BL_BUILD_TAG       固件构建标签（bl_config.h，每次出包递增）
 *   [4..5]   BL_PORT_ABI_VERSION 低 16 位
 *   [6]      nodeId
 *   [7]      s_activeCh（0/1；0xFF 表示未绑定）
 *   [8..11]  CAN1->FA1R         过滤器激活位图（bank0 应为 bit0=1）
 *   [12..15] CAN1->FM1R         bank0 应为 bit0=1（IDLIST，非 IDMASK）
 *   [16..19] CAN1->FS1R         bank0 应为 bit0=0（16-bit）
 *   [20..23] CAN1->sFilterRegister[0].FR1  期望 0x1600_13E0 一类，含 0x0A0<<5
 *   [24..27] CAN1->sFilterRegister[0].FR2  期望含 0x09F<<5
 *   [28..29] CAN1->FMR 低 16 位（FINIT / CAN2SB）
 */
#define BL_PORT_DIAG_LEN        30U
void bl_port_diag(uint8_t *out);

typedef enum {
    BL_OK             = 0,
    BL_ERR_PARAM      = 1,   /* 参数非法 / 地址或长度未按粒度对齐 */
    BL_ERR_NOT_INIT   = 2,   /* 未调用 bl_can_open_all() 等初始化 */
    BL_ERR_TIMEOUT    = 3,
    BL_ERR_FLASH      = 4,   /* HAL Flash 读/写/擦除失败 */
    BL_ERR_CAN        = 5,   /* CAN 发送/过滤配置失败 */
    BL_ERR_BUSOFF     = 6,
    BL_ERR_NO_FRAME   = 7,   /* 非阻塞收帧时无数据（非故障） */
    BL_ERR_NOT_BOUND  = 8,   /* 活动 CAN 通道尚未绑定（I-04） */
    BL_ERR_UNSUPPORTED= 9    /* 该平台不支持此操作 */
} blStatus_t;

/**
 * CAN 帧：标准帧 11-bit ID，DLC = 2~8；DLC<2 或 9~15 由应用层丢弃。
 * reserved[3] 为显式填充，保证 16 B 且无隐式 padding（便于 memcmp/整帧赋值）。
 */
typedef struct {
    uint32_t id;
    uint8_t  dlc;
    uint8_t  reserved[3];
    uint8_t  data[8];
} blCanFrame_t;

/**
 * CAN 通道枚举（I-04）
 * - 实际可用通道数由 bl_can_channel_count() 返回：F407VGT6 = 2、F103RCT6 = 1
 * - BL_CAN_CH_NONE 用于「未绑定」与绑定失败
 */
typedef enum {
    BL_CAN_CH1   = 0,
    BL_CAN_CH2   = 1,
    BL_CAN_CH_MAX= 2,
    BL_CAN_CH_NONE = 0xFFU
} blCanCh_t;

/* ==========================================================================
 * 1. Flash 接口
 *    分区/扇区表由 port/<chip>/bl_flash_map.c 提供；本契约只暴露地址 + 长度。
 *    F407VGT6 编程粒度 4 B(word)、擦除粒度 16/64/128 KB；
 *    F103RCT6 编程粒度 2 B(半字)、擦除粒度 2 KB。
 * ========================================================================== */

/** 读：任意地址、任意长度（Flash 为内存映射，可直接 memcpy） */
blStatus_t bl_flash_read(uint32_t addr, uint8_t *buf, uint32_t len);

/**
 * 写：addr 与 len 必须按 bl_flash_prog_gran() 对齐，否则 BL_ERR_PARAM。
 * 移植层不做补齐/缓存；应用层按 BL_BLOCK_SIZE(48 B) 整块缓冲后调用。
 */
blStatus_t bl_flash_write(uint32_t addr, const uint8_t *buf, uint32_t len);

/**
 * 擦：addr 必须等于擦除单元基地址，len 向上取整到擦除单元边界；
 * 移植层内部调用 bl_flash_make_erase_plan()。
 * 非对齐/越界返回 BL_ERR_PARAM，HAL 失败返回 BL_ERR_FLASH。
 */
blStatus_t bl_flash_erase(uint32_t addr, uint32_t len);

/** 整区擦：擦除 addr 所属分区的全部扇区/页（升级前擦暂存区、搬运前擦 APP 区） */
blStatus_t bl_flash_erase_bank(uint32_t addr);

/** 编程粒度（字节）：F407VGT6 = 4，F103RCT6 = 2 */
uint32_t bl_flash_prog_gran(void);

/** addr 所在擦除单元的大小（字节） */
uint32_t bl_flash_erase_gran(uint32_t addr);

/* ==========================================================================
 * 2. CAN 接口（含 I-04 通道动态绑定）
 *
 *    上电 → bl_can_open_all()  在两路 INRQ 阶段一次性配好
 *                               0x09F + PC2DEV(node) + DATA(node)
 *         → bl_can_poll()      WAIT_CMD 内轮询所有通道，回填到达通道
 *         → 收到 0x01        → bl_can_bind(ch) 仅记录活动通道（不再改过滤器、
 *                               不再 deinit 其余通道，避免运行期写共享 FMR）
 *         → 之后所有帧固定走活动通道，会话内不切换
 * ========================================================================== */

/** 可用通道数：F407VGT6 = 2、F103RCT6 = 1 */
uint8_t bl_can_channel_count(void);

/**
 * 初始化全部可用通道，位时间按 port/<chip>/bl_config.h；
 * 上电 INRQ 阶段一次性配好 0x09F + PC2DEV(node) + DATA(node) 三个 ID，
 * 其余 ID 一律硬件过滤。绑定前协议层只认 0x09F 上的 0x01/0x02，
 * 绑定后 bl_can_is_for_me() 再按 node 逐帧校验，故无需运行期改过滤器。
 * F407 需先使能 CAN1 时钟，CAN2 过滤器 bank 从 BL_CAN2_FILTER_BANK_START(14) 起；
 * CAN1/CAN2 共用 CAN1->FMR/FA1R/FRx，配置必须两路都未 LISTENING 时完成。
 */
blStatus_t bl_can_open_all(void);

/**
 * 非阻塞轮询「任一通道」收到的帧，回填通道号（绑定前使用）。
 * 无数据返回 BL_ERR_NO_FRAME（非故障）；绑定后仍可调用，但仅返回活动通道帧。
 */
blStatus_t bl_can_poll(blCanCh_t *ch, blCanFrame_t *frame);

/**
 * 绑定活动通道（I-04 核心接口）：
 * - 仅记录 s_activeCh，不再改过滤器、不再 deinit 其余通道
 *   （GD32F407 运行期写共享过滤器块会扰乱已生效 IDLIST，导致单播帧全丢）
 * - 幂等：重复绑定同一通道返回 BL_OK；绑定不同通道返回 BL_ERR_PARAM（会话内不换通道）
 * - 参数非法 / 超出 bl_can_channel_count() 返回 BL_ERR_PARAM
 */
blStatus_t bl_can_bind(blCanCh_t ch);

/** 当前活动通道；未绑定返回 BL_CAN_CH_NONE */
blCanCh_t bl_can_get_active(void);

/**
 * 配置指定通道的硬件 ID 过滤器（11-bit 标准 ID 列表）。
 * GD32F407 移植层只允许上电 INRQ 阶段由 bl_can_open_all() 内部配置一次，
 * 运行期调用返回 BL_ERR_UNSUPPORTED；保留接口供其它平台/调试使用。
 */
blStatus_t bl_can_set_filter(blCanCh_t ch, const uint32_t *ids, uint8_t n);

/** 发送：固定走活动通道；未绑定返回 BL_ERR_NOT_BOUND；len 必须 2~8 */
blStatus_t bl_can_send(uint32_t id, const uint8_t *data, uint8_t len);

/** 非阻塞接收：仅从活动通道取一帧；无数据返回 BL_ERR_NO_FRAME */
blStatus_t bl_can_recv(blCanFrame_t *frame);

/** 反初始化指定通道（跳转 APP 前调用 bl_can_deinit(bl_can_get_active())） */
blStatus_t bl_can_deinit(blCanCh_t ch);

/** Bus-Off 自动恢复指定通道；连续 3 次失败由应用层上报 0x88(0x05) */
blStatus_t bl_can_busoff_recover(blCanCh_t ch);

/* ==========================================================================
 * 3. 系统接口
 * ========================================================================== */

/**
 * 毫秒时基，上电后单调递增，32 位自然回绕（约 49.7 天）。
 * 应用层超时判断必须用回绕安全写法：((uint32_t)(bl_sys_ticks() - start) >= timeout)
 */
uint32_t bl_sys_ticks(void);

/** 阻塞延时（毫秒），内部需喂狗；不得在中断中调用 */
void bl_sys_delay_ms(uint32_t ms);

/** 系统复位，不返回 */
void bl_sys_reboot(void);

/** 全局中断开关：跳转 APP 前 bl_sys_irq_set(false) */
void bl_sys_irq_set(bool enable);

/** 喂狗：主循环及 Flash 擦除/搬运长循环中插点调用 */
void bl_sys_feed_wdg(void);

/**
 * 栈顶有效性判据：sp > SRAM_BASE && sp <= SRAM_TOP。
 * F407VGT6: 0x20000000~0x2001FFFF(128 KB)；F103RCT6: 0x20000000~0x2000BFFF(48 KB)。
 * 不得使用写死掩码（历史 iap.c 的 0x2FFE0000 只适配 F407）。
 */
bool bl_sys_is_valid_sp(uint32_t sp);

/**
 * 跳转到 APP：移植层负责关 SysTick、反初始化外设、设置 VTOR、设置 MSP 后跳转，不返回。
 * 调用方须先完成 bl_sys_irq_set(false) + bl_can_deinit(bl_can_get_active())。
 */
void bl_sys_jump_to_app(uint32_t addr);

/** 读取 Bootloader 镜像内固化的出厂 Node_ID（1~8，D-03）；非法值返回 0 */
uint8_t bl_sys_get_node_id(void);

/**
 * 【可选功能 #26】升级 / 通信状态指示灯状态上报（BL_USE_INDICATOR=1 时生效）
 *
 * 这是「应用层事件 → 板级 GPIO」的唯一出口，应用软件不接触任何引脚/寄存器。
 * 具体闪烁图案、引脚、亮电平由 sdk/Src/bl_indicator.c + sdk/Inc/bl_board.h 定义；
 * 关闭开关时本接口为空实现，调用点被编译期消除。
 *
 * 调用上下文：仅主循环/任务上下文（与其余系统接口一致），不可在中断中调用。
 * 事件的语义由应用层定义，板级负责翻译成电平节奏：
 *   BL_IND_OFF      跳转 APP 前熄灭
 *   BL_IND_BOOT     BOOT 驻留 / 等待握手：1 Hz 慢闪
 *   BL_IND_READY    通道绑定 / 握手就绪：2 Hz
 *   BL_IND_COMM     单帧通信活动事件：一次 40 ms 亮脉冲（仅 BOOT/READY 图案下生效）
 *   BL_IND_UPGRADING 升级块传输中：约 8 Hz 快闪
 *   BL_IND_VERIFY   全量校验中：4 Hz
 *   BL_IND_COPYING  重启后暂存区→APP 搬运中：4 Hz
 *   BL_IND_SUCCESS  升级完成 / DONE：常亮
 *   BL_IND_ERROR    失败 / Bus-Off / 会话超时：10 Hz 急闪
 */
typedef enum {
    BL_IND_OFF = 0,
    BL_IND_BOOT,
    BL_IND_READY,
    BL_IND_COMM,
    BL_IND_UPGRADING,
    BL_IND_VERIFY,
    BL_IND_COPYING,
    BL_IND_SUCCESS,
    BL_IND_ERROR,
    BL_IND_MAX
} blIndState_t;

void bl_sys_indicate(blIndState_t st);

/* ==========================================================================
 * 4. 契约约束摘要（移植层实现检查清单）
 * ==========================================================================
 *  [Flash]  6 个: read / write / erase / erase_bank / prog_gran / erase_gran
 *  [CAN]   10 个: channel_count / open_all / poll / bind / get_active /
 *                 set_filter / send / recv / deinit / busoff_recover
 *  [Sys]    8 个: ticks / delay_ms / reboot / irq_set / feed_wdg /
 *                 is_valid_sp / jump_to_app / get_node_id
 *  [ABI]    1 个: bl_port_abi_version
 *  [诊断]   1 个: bl_port_diag
 *  [可选]   1 个: bl_sys_indicate（BL_USE_INDICATOR；由 sdk/Src/bl_indicator.c 板级实现，
 *                 关闭时为空函数，保证 ABI 符号闭合）
 *  合计 27 个函数；前 26 个由 port/<chip>/bl_port.c 实现。
 *
 *  语义硬约束：
 *   - bl_can_open_all() 后仅 0x09F 可进；绑定前 bl_can_send/recv 返回 BL_ERR_NOT_BOUND；
 *   - bl_can_bind() 会话内幂等且不换通道；上位机禁止两路同时广播 0x01（2.2.3）；
 *   - bl_flash_write/erase 的对齐由应用层保证，移植层只校验、不补齐；
 *   - 升级期间只写 APP_INFO / OTA_BANK / OTA_INFO / APP 分区，BOOT 分区受
 *     Option Byte 写保护，移植层应拒绝写入并可在调试版置断言。
 * ========================================================================== */

#ifdef __cplusplus
}
#endif

#endif /* BL_PORT_H */
