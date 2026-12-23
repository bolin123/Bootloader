/**
 * @file    bl_config.h
 * @brief   F407VG 移植层配置 —— 分区 / Flash 页(扇区)表 / 位时间 / SRAM
 * @version v1.4
 * @note    本文件属于移植层 port/f407vg/，仅被 bl_port.c 与 bl_flash_map.c 引用。
 *          应用层 bl_app/ 只通过 bl_port.h 契约访问，不直接包含本文件里的硬件地址。
 *          分区数值来源：《通用Bootloader技术方案.md》v1.3 / 2.2.1、2.3。
 *
 * @note    【硬件实测为 GD32F407VGT6】
 *          GD32F407VG 与 STM32F407VG 同为 Cortex-M4F / LQFP100 / 1 MB Flash @0x08000000 /
 *          128 KB SRAM @0x20000000 + 64 KB TCM @0x10000000（GigaDevice.GD32F4xx_DFP），
 *          故分区表、扇区表、栈顶判据、VTOR 跳转与 CAN 位时间基准(APB1 42 MHz) 全部不变。
 *          BL_CHIP_IS_GD32 仅用于区分少量 ST 专有操作（见 sdk/Src/main.c 的 REVID/预取）。
 *          编译 STM32 目标时加 -DBL_CHIP_IS_GD32=0 即可。
 */
#ifndef BL_CONFIG_H
#define BL_CONFIG_H

#include <stdint.h>

/* ==========================================================================
 * 0. 芯片标识
 * ========================================================================== */
/* 目标芯片：1 = GD32F407VGT6（当前硬件），0 = STM32F407VGT6 */
#ifndef BL_CHIP_IS_GD32
#define BL_CHIP_IS_GD32             1
#endif

#if (BL_CHIP_IS_GD32 != 0)
#define BL_CHIP_NAME                "GD32F407VGT6"
#else
#define BL_CHIP_NAME                "STM32F407VGT6"
#endif
#define BL_CHIP_CORE                "Cortex-M4F"
/**
 * 固件构建标签：每次出可烧录固件手动递增，供 0x0E/0x8E 诊断读取，
 * 用于在现场确认设备里跑的到底是哪一版 BOOT（避免"改了代码但没重烧"）。
 * 0x1152 = 12/18 11:52 版（过滤器两阶段配置 + 广播诊断）。
 * 0x1153 = 12/18 13:15 版（修复 GD32 连发多帧只发首帧的 CAN 邮箱问题）。
 * 0x1154 = 12/18 13:40 版（修正 HAL 扇区编码，OTA 暂存区可正常擦除）。
 * 0x1155 = 12/19 版（分区重排 + 跳转前复位 RCC/开中断 + 放开版本回滚）。
 *          分区与旧版完全不兼容，上位机 BL_BUILD_TAG_MIN 同步提到 0x1155，
 *          防止现场拿旧 BOOT 与新固件包/新上位机混用。
 */
#define BL_BUILD_TAG                0x00001155UL
#define BL_CHIP_FLASH_BASE          0x08000000U
#define BL_CHIP_FLASH_SIZE          (1024U * 1024U)         /* 1 MB */
#define BL_CHIP_FLASH_SECTOR_CNT    12U                      /* S0~S11 */
#define BL_CHIP_FLASH_PROG_GRAN     4U                       /* x32 word, 1/2/4 B 中推荐 4 B */
/* 电压范围 2.7~3.6 V 对应 HAL FLASH_VOLTAGE_RANGE_3（宏值为 2，勿按序号写成 3）；
   x32 word 编程仅在该电压范围可用。bl_port.c 直接使用 HAL 宏。 */

/* HAL 擦除用扇区编码: FLASH_SECTOR_n = n（0~11），直接作为 e.Sector。
   HAL_FLASHEx_Erase() 内部按 1 步进循环 FLASH_Erase_Sector(index)，
   由 FLASH_Erase_Sector() 再 << FLASH_CR_SNB_Pos 写入 CR 的 SNB 位域。
   切勿写成 (n << 3)：那会让 e.Sector=64 被当成扇区 64，真机上
   FLASH_WaitForLastOperation 卡满 50 s，0x04 后永远等不到 0x84。 */
#define BL_FLASH_SECTOR_CODE(n)     ((uint32_t)(n))

/* ==========================================================================
 * 1. SRAM / 栈顶判据
 *    MSP 初值为栈顶地址(SRAM 末尾 + 1)，故判据为 sp > BASE && sp <= TOP
 * ========================================================================== */
#define BL_SRAM_BASE                0x20000000U
#define BL_SRAM_SIZE                (128U * 1024U)
#define BL_SRAM_TOP                 (BL_SRAM_BASE + BL_SRAM_SIZE)   /* 0x20020000 */
#define BL_CCRAM_BASE               0x10000000U
#define BL_CCRAM_SIZE               (64U * 1024U)

/* ==========================================================================
 * 2. 分区表（绝对地址，全部落在扇区边界）—— v1.5 布局
 *
 *  S0~S1  0x08000000  32 KB   Bootloader（Option Byte 写保护）
 *  S2     0x08008000  16 KB   APP_INFO（A/B 双槽各 8 KB，追加写 + headCrc 轮换）
 *  S3     0x0800C000  16 KB   OTA_INFO（独立可擦扇区，仅 20 B 有效数据）
 *  S4     0x08010000  64 KB   预留（不参与任何分区，升级/搬运均不得写入）
 *  S5~S7  0x08020000 384 KB   APP 区              【地址与容量不变】
 *  S8~S10 0x08080000 384 KB   暂存区(OTA Bank)   【地址与容量不变】
 *  S11    0x080E0000 128 KB   预留（原 OTA_INFO 位置，现整扇区保留）
 *
 *  合计 32+16+16+64+384+384+128 = 1024 KB。预留扇区计入 bl_flash_map.c 的
 *  分区表（writable=0），使自检的「连续覆盖整片 Flash」判据仍成立。
 * ========================================================================== */
#define BL_BOOT_START_ADDR          0x08000000U
#define BL_BOOT_SIZE                (32U * 1024U)
#define BL_BOOT_SECTOR_FIRST        0U
#define BL_BOOT_SECTOR_LAST         1U
#define BL_BOOT_WRP_MASK            0x0003U               /* OB WRP: S0~S1 */

#define BL_APP_INFO_ADDR            0x08008000U
#define BL_APP_INFO_SIZE            (16U * 1024U)
#define BL_APP_INFO_SECTOR          2U
#define BL_APP_INFO_SLOT_CNT        2U                    /* A/B 双槽 */
#define BL_APP_INFO_SLOT_SIZE       (BL_APP_INFO_SIZE / BL_APP_INFO_SLOT_CNT)  /* 8 KB */
#define BL_APP_INFO_SLOT_A_ADDR     (BL_APP_INFO_ADDR)                      /* 0x08008000 */
#define BL_APP_INFO_SLOT_B_ADDR     (BL_APP_INFO_ADDR + BL_APP_INFO_SLOT_SIZE) /* 0x0800A000 */
#define BL_APP_INFO_ENTRY_SIZE      36U                   /* sizeof(blImageHead_t), 9 words */
#define BL_APP_INFO_ENTRY_MAX       (BL_APP_INFO_SLOT_SIZE / BL_APP_INFO_ENTRY_SIZE) /* 227 */

#define BL_OTA_INFO_ADDR            0x0800C000U
#define BL_OTA_INFO_SIZE            (16U * 1024U)
#define BL_OTA_INFO_SECTOR          3U
#define BL_OTA_INFO_ENTRY_SIZE      20U                   /* sizeof(blOtaInfo_t) */

#define BL_RESERVED4_ADDR           0x08010000U
#define BL_RESERVED4_SIZE           (64U * 1024U)
#define BL_RESERVED4_SECTOR         4U

#define BL_APP_START_ADDR           0x08020000U
#define BL_APP_MAX_SIZE             (384U * 1024U)
#define BL_APP_SECTOR_FIRST         5U
#define BL_APP_SECTOR_LAST          7U

#define BL_OTA_START_ADDR           0x08080000U
#define BL_OTA_BANK_SIZE            (384U * 1024U)
#define BL_OTA_SECTOR_FIRST         8U
#define BL_OTA_SECTOR_LAST          10U

#define BL_RESERVED11_ADDR          0x080E0000U
#define BL_RESERVED11_SIZE          (128U * 1024U)
#define BL_RESERVED11_SECTOR        11U

#define BL_PARTITION_CNT            7U

/* ==========================================================================
 * 3. CAN 位时间（I-02: 21/6/1/1 = Prescaler/BS1/BS2/SJW）
 *    42 MHz / (21 * (1+6+1)) = 250 kbps，采样点 (1+6)/8 = 87.5%
 * ========================================================================== */
#define BL_CAN_APB1_CLK_HZ          42000000UL
#define BL_CAN_PRESCALER            21U
#define BL_CAN_BS1_TQ               6U
#define BL_CAN_BS2_TQ               1U
#define BL_CAN_SJW_TQ               1U
#define BL_CAN_TQ_PER_BIT           (1U + BL_CAN_BS1_TQ + BL_CAN_BS2_TQ)  /* 8 */
#define BL_CAN_BAUD                 (BL_CAN_APB1_CLK_HZ / (BL_CAN_PRESCALER * BL_CAN_TQ_PER_BIT))
#define BL_CAN_SAMPLE_POINT_Q8      ((1U + BL_CAN_BS1_TQ) * 256U / BL_CAN_TQ_PER_BIT) /* 224 = 87.5% */

#define BL_CAN_CHANNEL_CNT          2U                    /* CAN1 + CAN2 */
#define BL_CAN2_FILTER_BANK_START   14U                   /* SlaveStartFilterBank */
#define BL_CAN_FILTER_BANK_CNT      28U

/* ==========================================================================
 * 4. 升级参数
 * ========================================================================== */
#define BL_BLOCK_SIZE               48U
#define BL_FW_ALIGN                 8U
#define BL_FW_PAD_BYTE              0xFFU
#define BL_FLASH_WRITE_GRAN         BL_CHIP_FLASH_PROG_GRAN

/* --------------------------------------------------------------------------
 * 4.1 协议 ID 分段（D-01，方案 2.5.2）
 *     供 bl_can_bind() 配置硬件过滤器，也供 bl_app/ 组帧使用。
 *     放在 bl_config.h 是为了让应用层与移植层共用同一份定义，避免漂移。
 * -------------------------------------------------------------------------- */
#define BL_ID_BROADCAST             0x09FU
#define BL_ID_PC2DEV(n)             (0x0A0U + ((uint32_t)(n) - 1U))   /* 0x0A0~0x0A7 */
#define BL_ID_DEV2PC(n)             (0x0A8U + ((uint32_t)(n) - 1U))   /* 0x0A8~0x0AF */
#define BL_ID_DATA(n)               (0x0B0U + ((uint32_t)(n) - 1U))   /* 0x0B0~0x0B7 */
#define BL_ID_SEG_END               0x13FU

/* --------------------------------------------------------------------------
 * 4.2 出厂 Node_ID 固化位置（D-03，方案 2.3.1）
 *     Bootloader 区最后 8 字节，布局 = blNodeCfg_t（见 bl_port.c）：
 *       [0..3] magic   = 0x424C4E44 ('BLND')，小端写入 44 4E 4C 42
 *       [4]    nodeId  = 1~8
 *       [5..7] reserved = 0xFF
 *     由 mergeBin 打包工具写入；Keil 分散加载需把该 8 字节保留
 *     （不参与代码/常量分配，且必须 8 字节对齐）。
 *     注意：结构体为 8 字节，不能只保留最后 4 字节，否则 nodeId 会读到
 *     0x08008000（APP_INFO 扇区首字节）而使 bl_can_proto_init() 失败。
 * -------------------------------------------------------------------------- */
#define BL_NODE_ID_CFG_SIZE         8U
#define BL_NODE_ID_ADDR             (BL_BOOT_START_ADDR + BL_BOOT_SIZE - BL_NODE_ID_CFG_SIZE)  /* 0x08007FF8 */
#define BL_NODE_ID_MAGIC            0x424C4E44UL   /* 'BLND' */

/* --------------------------------------------------------------------------
 * 4.3 出厂 Node_ID 丢失时的兜底值（救砖 / 免注入烧录）
 *     只要保留区被抹成 0xFF、magic 损坏或 nodeId 越界，bl_sys_get_node_id()
 *     就返回本默认值，使 bl_can_proto_init() 必然成功：两路 CAN 照常监听
 *     0x09F、照常回 0x82、照常绑定并放行 PC2DEV(n)/DATA(n)，握手与升级
 *     能力永不因 Node_ID 丢失而丧失（"软砖"被根除）。
 *
 *     允许所有未烧写板子共用同一默认 ID：现场手动给总线上其余设备掉电、
 *     只保留一台即可单台升级（I-04 通道绑定 + 一机一包在单台场景成立）。
 *     上位机对 nodeId == 默认值 的设备进入「救砖模式」，忽略包内 nodeId
 *     比对并打 WARN；正式量产仍建议 boot-inject 固化唯一 Node_ID。
 *
 *     改默认值只需改此宏（1~8），Keil 亦可用 -DBL_NODE_ID_DEFAULT=1 覆盖。
 *     置 BL_NODE_ID_FALLBACK_ENABLE=0 可恢复旧的「严格一机一包」语义。
 * -------------------------------------------------------------------------- */
#ifndef BL_NODE_ID_DEFAULT
#define BL_NODE_ID_DEFAULT          1U
#endif
#ifndef BL_NODE_ID_FALLBACK_ENABLE
#define BL_NODE_ID_FALLBACK_ENABLE  1
#endif

/* ==========================================================================
 * 5. Flash 页(扇区)表 / 分区表数据类型
 *    F407 无「页」概念，擦除单元为扇区(sector)；此处「页表」即擦除单元描述表。
 * ========================================================================== */
typedef struct {
    uint8_t  index;       /* 扇区号 0..11 */
    uint32_t base;        /* 扇区基地址 */
    uint32_t size;        /* 扇区字节数 */
    uint32_t halSector;   /* FLASH_SECTOR_n 编码，供 bl_port.c 调 HAL_FLASHEx_Erase */
    uint32_t wrpBit;      /* Option Byte 写保护位（OB_WRP_Sector_n），0 表示不保护 */
} blFlashSector_t;

/* 枚举顺序必须按 Flash 地址递增，与 bl_flash_map.c 的 s_parts[] 顺序一致
   （bl_flash_map_self_check() 校验 p->id == i 且分区连续覆盖整片 Flash）。 */
typedef enum {
    BL_PART_BOOT = 0,
    BL_PART_APP_INFO,
    BL_PART_OTA_INFO,
    BL_PART_RESERVED_4,
    BL_PART_APP,
    BL_PART_OTA_BANK,
    BL_PART_RESERVED_11,
    BL_PART_COUNT
} blPartitionId_t;

typedef struct {
    blPartitionId_t id;
    const char      *name;
    uint32_t         base;
    uint32_t         size;
    uint8_t          sectorFirst;
    uint8_t          sectorLast;
    uint8_t          writable;    /* 升级期间可写: 1 */
    uint8_t          reserved;
} blPartition_t;

typedef enum {
    BL_MAP_OK = 0,
    BL_MAP_ERR_PARAM,
    BL_MAP_ERR_ADDR,
    BL_MAP_ERR_ALIGN,
    BL_MAP_ERR_RANGE,
    BL_MAP_ERR_PARTITION,
    BL_MAP_ERR_TABLE
} blMapResult_t;

typedef struct {
    uint8_t  first;       /* 需擦除的首扇区号 */
    uint8_t  last;        /* 需擦除的末扇区号 */
    uint8_t  count;
    uint8_t  reserved;
    uint32_t base;        /* 对齐后的擦除起始地址 */
    uint32_t bytes;       /* 对齐后的擦除总字节数 */
} blErasePlan_t;

/* ==========================================================================
 * 6. 编译期一致性断言（Keil ARMCC/ARMCLANG 均支持 typedef char 技巧）
 * ========================================================================== */
#define BL_STATIC_ASSERT(name, cond) typedef char bl_static_assert_##name[((cond) ? 1 : -1)]

BL_STATIC_ASSERT(flash_total, (BL_CHIP_FLASH_SIZE == (4U*16U*1024U + 64U*1024U + 7U*128U*1024U)));
BL_STATIC_ASSERT(part_total,  (BL_BOOT_SIZE + BL_APP_INFO_SIZE + BL_OTA_INFO_SIZE \
                               + BL_RESERVED4_SIZE + BL_APP_MAX_SIZE \
                               + BL_OTA_BANK_SIZE + BL_RESERVED11_SIZE) == BL_CHIP_FLASH_SIZE);
BL_STATIC_ASSERT(app_eq_bank, (BL_APP_MAX_SIZE == BL_OTA_BANK_SIZE));
BL_STATIC_ASSERT(boot_addr,   (BL_BOOT_START_ADDR == BL_CHIP_FLASH_BASE));
BL_STATIC_ASSERT(app_info_addr,(BL_APP_INFO_ADDR == (BL_BOOT_START_ADDR + BL_BOOT_SIZE)));
BL_STATIC_ASSERT(ota_info_addr,(BL_OTA_INFO_ADDR == (BL_APP_INFO_ADDR + BL_APP_INFO_SIZE)));
BL_STATIC_ASSERT(reserved4_addr,(BL_RESERVED4_ADDR == (BL_OTA_INFO_ADDR + BL_OTA_INFO_SIZE)));
BL_STATIC_ASSERT(app_addr,    (BL_APP_START_ADDR == (BL_RESERVED4_ADDR + BL_RESERVED4_SIZE)));
BL_STATIC_ASSERT(ota_addr,    (BL_OTA_START_ADDR == (BL_APP_START_ADDR + BL_APP_MAX_SIZE)));
BL_STATIC_ASSERT(reserved11_addr,(BL_RESERVED11_ADDR == (BL_OTA_START_ADDR + BL_OTA_BANK_SIZE)));
BL_STATIC_ASSERT(flash_end,   (BL_RESERVED11_ADDR + BL_RESERVED11_SIZE) == (BL_CHIP_FLASH_BASE + BL_CHIP_FLASH_SIZE));
BL_STATIC_ASSERT(can_baud,    (BL_CAN_BAUD == 250000UL));
BL_STATIC_ASSERT(can_sample,  (BL_CAN_SAMPLE_POINT_Q8 == 224U));
BL_STATIC_ASSERT(block_align, (BL_BLOCK_SIZE % BL_FLASH_WRITE_GRAN == 0U) && (BL_BLOCK_SIZE % BL_FW_ALIGN == 0U));
BL_STATIC_ASSERT(head_align,  (BL_APP_INFO_ENTRY_SIZE % BL_FLASH_WRITE_GRAN == 0U));
BL_STATIC_ASSERT(ota_align,   (BL_OTA_INFO_ENTRY_SIZE % BL_FLASH_WRITE_GRAN == 0U));
BL_STATIC_ASSERT(sram_top,    (BL_SRAM_TOP == 0x20020000U));
BL_STATIC_ASSERT(id_seg,      (BL_ID_PC2DEV(1U) == 0x0A0U) && (BL_ID_DEV2PC(8U) == 0x0AFU) \
                              && (BL_ID_DATA(8U) == 0x0B7U) && (BL_ID_SEG_END == 0x13FU));
BL_STATIC_ASSERT(node_cfg,    (BL_NODE_ID_ADDR == 0x08007FF8U) \
                              && (BL_NODE_ID_ADDR % 8U == 0U) \
                              && (BL_NODE_ID_CFG_SIZE == 8U) \
                              && (BL_NODE_ID_ADDR + BL_NODE_ID_CFG_SIZE \
                                  == BL_BOOT_START_ADDR + BL_BOOT_SIZE));
BL_STATIC_ASSERT(node_default,(BL_NODE_ID_DEFAULT >= 1U) && (BL_NODE_ID_DEFAULT <= 8U));

#endif /* BL_CONFIG_H */
