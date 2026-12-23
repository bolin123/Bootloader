/**
 * @file    blpack_image.h
 * @brief   36 B blImageHead_t 显式字节序列化 + headCrc + 头校验
 * @note    方案 v1.0 §4。与 bl_app/bl_image.h 的 blImageHead_t、
 *          BootloaderTool/src/FirmwarePackage.cpp 的偏移注释完全一致。
 *          工具用显式偏移读写，不用 memcpy(struct)，杜绝 padding / 大小端漂移。
 *
 * 偏移速查：
 *   magic0 headSize4 headCrc6 fwSize8 fwCrc3212 loadAddr16 devType20
 *   nodeId22 hwVer23 verMajor24 verMinor25 保留26 保留27 sn28 flags32
 * 版本号统一为 major.minor 两位；偏移 26/27 均为保留字节，恒写 0。
 * 旧包偏移 26 可能是旧版 build 号，解析时读出但不参与版本比较/显示。
 */
#ifndef BLPACK_IMAGE_H
#define BLPACK_IMAGE_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "blpack_error.h"
#include "blpack_platform.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- 常量（附录 A） ---- */
#define BP_IMAGE_MAGIC        0x4F544141UL   /* 'OTAA' */
#define BP_IMAGE_HEAD_SIZE    36U
#define BP_NODE_ID_MAGIC      0x424C4E44UL   /* 'BLND' */
#define BP_NODE_ID_CFG_SIZE   8U
#define BP_FW_ALIGN           8U
#define BP_FW_PAD_BYTE        0xFFU
#define BP_FLAG_VALID         0x00000001UL
#define BP_FLAG_PENDING       0x00000002UL
#define BP_FLAG_SIGNED        0x00000004UL   /* R-06，必须为 0 */
#define BP_NODE_ID_MIN        1U
#define BP_NODE_ID_MAX        8U
/* DevType：1~12 为旧协议 12 类有效型号；0 = 未知/未编程/通配。
   设备无有效 APP_INFO 时 0x82/0x83 按协议返回全 0x00，
   故允许 0 号通配包用于空片首次烧录（不推荐，见 doc/DevType空片首次升级说明.md）。 */
#define BP_DEVTYPE_WILDCARD   0U
#define BP_DEVTYPE_MIN        0U
#define BP_DEVTYPE_MAX        12U

#define BP_OFF_MAGIC      0U
#define BP_OFF_HEADSIZE   4U
#define BP_OFF_HEADCRC    6U
#define BP_OFF_FWSIZE     8U
#define BP_OFF_FWCRC32    12U
#define BP_OFF_LOADADDR   16U
#define BP_OFF_DEVTYPE    20U
#define BP_OFF_NODEID     22U
#define BP_OFF_HWVER      23U
#define BP_OFF_VERMAJOR   24U
#define BP_OFF_VERMINOR   25U
#define BP_OFF_RESERVED0  26U   /* 保留字节：不属于版本号，恒 0 */
#define BP_OFF_RESERVED   27U
#define BP_OFF_SN         28U
#define BP_OFF_FLAGS      32U

/** 用户在 GUI 表单 / CLI 填写的可变元数据（fwSize/fwCrc32/loadAddr 由打包流程填入） */
typedef struct {
    uint16_t devType;
    uint8_t  nodeId;
    uint8_t  hwVer;
    uint8_t  verMajor;
    uint8_t  verMinor;   /* 版本号只有 major.minor 两段 */
    uint32_t sn;
    uint32_t flags;
} bpMeta_t;

/** 解析后的完整 36 B 头 */
typedef struct {
    uint32_t magic;
    uint16_t headSize;
    uint16_t headCrc;
    uint32_t fwSize;
    uint32_t fwCrc32;
    uint32_t loadAddr;
    uint16_t devType;
    uint8_t  nodeId;
    uint8_t  hwVer;
    uint8_t  verMajor;
    uint8_t  verMinor;
    uint8_t  reserved0;  /* 偏移 26：旧包兼容记录，不属于版本号 */
    uint8_t  reserved;
    uint32_t sn;
    uint32_t flags;
} bpHead_t;

/* ---- 小端读写 ---- */
void     bp_put_u16le(uint8_t *p, uint16_t v);
void     bp_put_u32le(uint8_t *p, uint32_t v);
uint16_t bp_get_u16le(const uint8_t *p);
uint32_t bp_get_u32le(const uint8_t *p);

/* ---- 头构造 / 解析 ---- */
/** 组装 36 B 头（含 headCrc 回填）；调用前 meta 须已通过 bp_meta_check() */
void bp_head_build(uint8_t head[BP_IMAGE_HEAD_SIZE], const bpMeta_t *meta,
                   uint32_t fwSize, uint32_t fwCrc32, uint32_t loadAddr);

/** 解析 36 B 头到 bpHead_t */
void bp_head_unpack(const uint8_t head[BP_IMAGE_HEAD_SIZE], bpHead_t *out);

/** headCrc：把 offset 6/7 置 0 后 CRC16 覆盖整个 36 B，与 bl_image_head_crc() 一致 */
uint16_t bp_head_crc(const uint8_t head[BP_IMAGE_HEAD_SIZE]);

/* ---- 元数据 / 头校验 ---- */
/** 防呆 1/2/8：nodeId、devType、flags */
bpStatus_t bp_meta_check(const bpMeta_t *meta, char *err, size_t errsz);

/**
 * 头校验（与 FirmwarePackage::load() 前半段等价）：
 * magic / headSize / headCrc / nodeId 范围 / loadAddr / fwSize 上限与 8B 对齐 / flags。
 * plat == BP_PLAT_COUNT 时按「两个平台白名单 + 384 KB 上限」宽松比对（info 子命令）。
 */
bpStatus_t bp_head_check(const uint8_t head[BP_IMAGE_HEAD_SIZE], bpPlatform_t plat,
                         char *err, size_t errsz);

#ifdef __cplusplus
}
#endif

#endif /* BLPACK_IMAGE_H */
