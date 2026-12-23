/**
 * @file    bl_image.h
 * @brief   协议宏 / 镜像头 / OTA 信息结构 / 镜像持久化服务
 * @version v1.3
 * @note    方案 2.3、2.5.4、2.5.7。ID 分段、块大小、分区宏来自 port/<chip>/bl_config.h，
 *          应用层与移植层共用同一份定义，避免漂移。
 */
#ifndef BL_IMAGE_H
#define BL_IMAGE_H

#include <stdint.h>
#include <stdbool.h>
#include "bl_port.h"
#include "bl_config.h"

/* ==========================================================================
 * 1. 指令集（方案 2.5.4；bit7 为方向位：0=上位机发出, 1=设备发出）
 * ========================================================================== */
#define BL_CMD_TERMINATE      0x01U   /* 0x09F 广播, "@VKEEN"(6)+Token低8(1) */
#define BL_CMD_ENUM           0x02U   /* 0x09F 广播, Token(1) */
#define BL_CMD_INFO_QUERY     0x03U
#define BL_CMD_NOTIFY         0x04U   /* DevType(1)+TargetVer(2)+Token(4) */
#define BL_CMD_INFO_REPLY     0x05U   /* Sub(1)+Value(4) */
#define BL_CMD_DATA           0x07U   /* BL_ID_DATA(n), Seq(1)+Data(6) */
#define BL_CMD_REBOOT         0x09U   /* Token(4) */
#define BL_CMD_ABORT          0x0AU   /* Token(4) */
#define BL_CMD_HEARTBEAT      0x0BU   /* State(1) */
#define BL_CMD_DIAG           0x0EU   /* 0x09F 广播, Sub(1)=0；读设备诊断快照 */

#define BL_CMD_ENUM_REPLY     0x82U
#define BL_CMD_INFO_REPORT    0x83U
#define BL_CMD_READY          0x84U   /* Result(1)+EraseMs(2) */
#define BL_CMD_INFO_REQUEST   0x85U   /* Sub(1) */
#define BL_CMD_DATA_REQUEST   0x86U   /* Offset(4)+Size(2)+Seq(1) */
#define BL_CMD_BLOCK_ACK      0x87U   /* Seq(1)+BlockCrc16(2) */
#define BL_CMD_RESULT         0x88U   /* Result(1)+RecvSize(4) */
#define BL_CMD_HEARTBEAT_ACK  0x8BU
#define BL_CMD_DIAG_REPORT    0x8EU   /* Sub(1)+Data(6)，共 5 帧 / 30 B 快照 */

#define BL_CMD_DIR_MASK       0x80U
#define BL_CMD_IS_FROM_DEV(c) (((c) & BL_CMD_DIR_MASK) != 0U)

/* 0x85 / 0x05 的 Sub_Cmd_ID */
#define BL_SUB_FW_SIZE        1U
#define BL_SUB_FW_CRC32       2U
#define BL_SUB_LOAD_ADDR      3U
#define BL_SUB_BLOCK_SIZE     4U
#define BL_SUB_COUNT          4U

/* 0x88 结果码（方案 2.5.7） */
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

/* ==========================================================================
 * 2. 超时与重传（方案 2.5.7；I-03 T_HANDSHAKE=120s, I-05 48B）
 * ========================================================================== */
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

#define BL_FRAMES_PER_BLOCK   (BL_BLOCK_SIZE / 6U)   /* 6 B 数据/帧 → 8 */
#define BL_SEQ_MAX            (BL_FRAMES_PER_BLOCK - 1U)

/* ==========================================================================
 * 3. 镜像结构（36 B / 20 B，与 bl_config.h 的 ENTRY_SIZE 断言互校）
 * ========================================================================== */
#define BL_IMAGE_MAGIC        0x4F544141UL   /* 'OTAA' */
#define BL_OTA_FLAG           0xEBU
#define BL_IMAGE_FLAG_VALID   0x00000001UL
#define BL_IMAGE_FLAG_PENDING 0x00000002UL
#define BL_IMAGE_FLAG_SIGNED  0x00000004UL   /* R-06 预留 */

typedef struct {
    uint32_t magic;
    uint16_t headSize;
    uint16_t headCrc;       /* CRC16 覆盖本结构（该字段置 0） */
    uint32_t fwSize;        /* 对齐后长度 */
    uint32_t fwCrc32;       /* CRC-32/MPEG-2, 覆盖 [0, fwSize) */
    uint32_t loadAddr;      /* BL_APP_START_ADDR */
    uint16_t devType;
    uint8_t  nodeId;        /* D-03 出厂烧写 */
    uint8_t  hwVer;
    uint8_t  verMajor;
    uint8_t  verMinor;
    uint8_t  verBuild;
    uint8_t  reserved;
    uint32_t sn;
    uint32_t flags;
} blImageHead_t;

typedef struct {
    uint8_t  newflag;       /* BL_OTA_FLAG */
    uint8_t  reserved[3];
    uint32_t binAddress;    /* 暂存区地址 */
    uint32_t binSize;
    uint32_t crc32;
    uint32_t headCrc;       /* CRC16 覆盖前 16 B */
} blOtaInfo_t;

/* ==========================================================================
 * 4. 小端读写助手（所有多字节字段小端，方案 2.5.1）
 * ========================================================================== */
static inline void bl_put_u16le(uint8_t *p, uint16_t v)
{ p[0] = (uint8_t)(v & 0xFFU); p[1] = (uint8_t)(v >> 8U); }
static inline void bl_put_u32le(uint8_t *p, uint32_t v)
{ p[0] = (uint8_t)(v); p[1] = (uint8_t)(v >> 8U);
  p[2] = (uint8_t)(v >> 16U); p[3] = (uint8_t)(v >> 24U); }
static inline uint16_t bl_get_u16le(const uint8_t *p)
{ return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8U)); }
static inline uint32_t bl_get_u32le(const uint8_t *p)
{ return (uint32_t)p[0] | ((uint32_t)p[1] << 8U) |
         ((uint32_t)p[2] << 16U) | ((uint32_t)p[3] << 24U); }

/* ==========================================================================
 * 5. 镜像持久化服务（bl_image.c）
 * ========================================================================== */

/** 头自身 CRC16：把 headCrc 字段置 0 后覆盖整个结构 */
uint16_t bl_image_head_crc(const blImageHead_t *head);

/** 校验头：magic + headSize + headCrc + nodeId + loadAddr + fwSize 范围 */
bool bl_image_head_valid(const blImageHead_t *head);

/** 读取当前有效 APP_INFO（优先 A 槽最后一个有效条目，再查 B 槽） */
bool bl_image_read_active_head(blImageHead_t *out);

/** A/B 双备份追加写；槽位写满时擦信息扇区后从 0 重写 */
blStatus_t bl_image_write_head(const blImageHead_t *head);

/** OTA_INFO 读写/清除 */
bool bl_image_ota_info_read(blOtaInfo_t *out);
blStatus_t bl_image_ota_info_write(const blOtaInfo_t *info);
blStatus_t bl_image_ota_info_clear(void);

/* ==========================================================================
 * 6. 编译期一致性断言
 * ========================================================================== */
BL_STATIC_ASSERT(head_size,     sizeof(blImageHead_t) == BL_APP_INFO_ENTRY_SIZE);
BL_STATIC_ASSERT(ota_info_size, sizeof(blOtaInfo_t) == BL_OTA_INFO_ENTRY_SIZE);
BL_STATIC_ASSERT(frames_8,      BL_FRAMES_PER_BLOCK == 8U);
BL_STATIC_ASSERT(block_48,      BL_BLOCK_SIZE == 48U);
BL_STATIC_ASSERT(handshake_120s,BL_T_HANDSHAKE_MS == 120000U);
BL_STATIC_ASSERT(cmd_direction, BL_CMD_IS_FROM_DEV(BL_CMD_RESULT) &&
                                !BL_CMD_IS_FROM_DEV(BL_CMD_NOTIFY));

#endif /* BL_IMAGE_H */
