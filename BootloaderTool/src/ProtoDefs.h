/**
 * @file    ProtoDefs.h
 * @brief   上位机协议常量（与 MCU 侧同源镜像）
 * @note    来源：bl_app/bl_image.h + port/f407vg/bl_config.h（v1.3）。
 *          联调前须核对；静态断言防止两侧关键值漂移。
 */
#ifndef PROTO_DEFS_H
#define PROTO_DEFS_H

#include <stdint.h>

/* ---- ID 分段（D-01） ---- */
#define BL_ID_BROADCAST      0x09FU
#define BL_ID_PC2DEV(n)      (0x0A0U + ((uint32_t)(n) - 1U))
#define BL_ID_DEV2PC(n)      (0x0A8U + ((uint32_t)(n) - 1U))
#define BL_ID_DATA(n)        (0x0B0U + ((uint32_t)(n) - 1U))
#define BL_ID_SEG_END         0x13FU
#define BL_NODE_ID_MIN        1U
#define BL_NODE_ID_MAX        8U
/* 与 Bootloader/port/f407vg/bl_config.h 的 BL_NODE_ID_DEFAULT 保持一致：
   Node_ID 保留区被抹掉时固件回落到此值，上位机据此进入「救砖模式」 */
#define BL_NODE_ID_DEFAULT    1U

/* ---- 指令集（bit7 = 方向位） ---- */
#define BL_CMD_TERMINATE      0x01U
#define BL_CMD_ENUM           0x02U
#define BL_CMD_INFO_QUERY     0x03U
#define BL_CMD_NOTIFY         0x04U
#define BL_CMD_INFO_REPLY     0x05U
#define BL_CMD_DATA           0x07U
#define BL_CMD_REBOOT         0x09U
#define BL_CMD_ABORT          0x0AU
#define BL_CMD_HEARTBEAT      0x0BU
#define BL_CMD_DIAG           0x0EU   /* 0x09F 广播：读设备诊断快照 */

/* 与 Bootloader/port/f407vg/bl_config.h 的 BL_BUILD_TAG 一致；
   低于该值说明设备里不是最新 BOOT，必须重烧 */
#define BL_BUILD_TAG_MIN      0x1155U

#define BL_CMD_ENUM_REPLY     0x82U
#define BL_CMD_INFO_REPORT    0x83U
#define BL_CMD_READY          0x84U
#define BL_CMD_INFO_REQUEST   0x85U
#define BL_CMD_DATA_REQUEST   0x86U
#define BL_CMD_BLOCK_ACK      0x87U
#define BL_CMD_RESULT         0x88U
#define BL_CMD_HEARTBEAT_ACK  0x8BU
#define BL_CMD_DIAG_REPORT    0x8EU   /* Sub(1)+Data(6)，共 5 帧 / 30 B */
#define BL_CMD_DIR_MASK       0x80U
#define BL_CMD_IS_FROM_DEV(c) (((c) & BL_CMD_DIR_MASK) != 0U)

/* ---- Sub / 结果码 ---- */
#define BL_SUB_FW_SIZE        1U
#define BL_SUB_FW_CRC32       2U
#define BL_SUB_LOAD_ADDR      3U
#define BL_SUB_BLOCK_SIZE     4U
#define BL_SUB_COUNT          4U

#define BL_RES_OK             0x00U
#define BL_RES_CRC_ERR        0x01U
#define BL_RES_SIZE_ERR       0x02U
#define BL_RES_ERASE_ERR      0x03U
#define BL_RES_TIMEOUT        0x04U
#define BL_RES_BUSOFF         0x05U
#define BL_RES_MISMATCH       0x06U
#define BL_RES_NO_SPACE       0x07U
#define BL_RES_VER_BACK       0x08U
#define BL_RES_TOKEN_ERR      0x09U
#define BL_RES_APPINFO_ERR    0x0AU

/* ---- 超时 / 块（I-03 / I-05） ---- */
#define BL_T_WAIT_CMD_MS      1000U
#define BL_T_HANDSHAKE_MS     120000U
#define BL_T_ENUM_MS          50U
#define BL_T_RESP_MS          50U
#define BL_T_FRAME_MS         10U
#define BL_T_ERASE_MS         2000U
#define BL_T_SESSION_MS       30000U
#define BL_T_DONE_MS          30000U
#define BL_T_HEARTBEAT_MS     1000U
#define BL_MAX_RETRY          3U

/* 0x04 之后设备要擦除 OTA 暂存区（F407 为 3 个 128 KB 扇区），期间 CAN 收帧
   与心跳应答被阻塞。收到 0x84 前把「连续心跳无 0x8B」判死阈值临时放宽到
   12 次（12 s），避免 GD32 扇区擦除稍慢就误判掉线；收到 0x84/0x8B 后恢复 3。 */
#define BL_HB_MISS_LIMIT      3
#define BL_HB_MISS_LIMIT_ERASE 30

#define BL_BLOCK_SIZE         48U
#define BL_FRAMES_PER_BLOCK   (BL_BLOCK_SIZE / 6U)
#define BL_SEQ_MAX            (BL_FRAMES_PER_BLOCK - 1U)
#define BL_FW_ALIGN           8U
#define BL_FW_PAD_BYTE        0xFFU

/* 末块不足 BL_BLOCK_SIZE 时上位机与固件都按 BL_FW_PAD_BYTE 补齐后整块写入，
   因此设备 0x88.RecvSize 上报的是「补齐后写入字节数」而非净 fwSize：
   RecvSize = BL_PADDED_SIZE(fwSize) = 块数 * 48。fwSize 只按 8 字节对齐。 */
#define BL_PADDED_SIZE(sz)   ((((uint32_t)(sz) + BL_BLOCK_SIZE - 1U) / BL_BLOCK_SIZE) * BL_BLOCK_SIZE)
#define BL_BLOCK_COUNT(sz)   ((int)(BL_PADDED_SIZE(sz) / BL_BLOCK_SIZE))

/* ---- 镜像 / 平台 ---- */
#define BL_IMAGE_MAGIC        0x4F544141UL
#define BL_IMAGE_HEAD_SIZE    36U
#define BL_OTA_INFO_SIZE      20U
#define BL_APP_START_F407     0x08020000UL
#define BL_APP_START_F103     0x0800A000UL
#define BL_APP_MAX_F407      (384U * 1024U)
#define BL_APP_MAX_F103      (108U * 1024U)

/* ---- 广播 magic ---- */
#define BL_MAGIC_STR          "@VKEEN"
#define BL_MAGIC_LEN          6U

/* ---- 编译期一致性断言 ---- */
#ifdef __cplusplus
static_assert(BL_BLOCK_SIZE == 48U, "block size drift");
static_assert(BL_FRAMES_PER_BLOCK == 8U, "frames per block drift");
static_assert(BL_T_HANDSHAKE_MS == 120000U, "handshake drift");
static_assert(BL_ID_BROADCAST == 0x09FU, "broadcast id drift");
static_assert(BL_ID_PC2DEV(3) == 0x0A2U, "pc2dev id drift");
static_assert(BL_ID_DEV2PC(3) == 0x0AAU, "dev2pc id drift");
static_assert(BL_ID_DATA(3) == 0x0B2U, "data id drift");
static_assert(BL_IMAGE_HEAD_SIZE == 36U, "head size drift");
#endif

#endif /* PROTO_DEFS_H */
