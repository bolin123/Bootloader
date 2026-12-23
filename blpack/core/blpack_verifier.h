/**
 * @file    blpack_verifier.h
 * @brief   已有合并包逐项校验并出报告
 * @note    方案 v1.0 §6.2。校验顺序与 BootloaderTool/src/FirmwarePackage::load() 等价：
 *          magic/headSize → headCrc → 字段解析 → nodeId → loadAddr → fwSize →
 *          长度/对齐 → 固件 CRC32。用于 pack 输出自检与 verify/info 子命令。
 */
#ifndef BLPACK_VERIFIER_H
#define BLPACK_VERIFIER_H

#include <stdint.h>
#include "blpack_error.h"
#include "blpack_image.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bpHead_t head;            /* 解析出的 36 B 头 */
    uint32_t fileSize;         /* 实际文件长度 */
    uint32_t fwCrcRecalc;      /* 对固件数据重算的 CRC32 */
    uint16_t headCrcRecalc;    /* 对 36 B 头重算的 CRC16 */
    char     path[1024];
} bpVerifyReport_t;

/**
 * plat == BP_PLAT_COUNT 时按两个平台白名单 + 384 KB 上限宽松比对（info）。
 * 其余按指定平台严格比对 loadAddr / APP_MAX。
 */
bpStatus_t bp_verify(const char *path, bpPlatform_t plat,
                     bpVerifyReport_t *rep, char *err, size_t errsz);

#ifdef __cplusplus
}
#endif

#endif /* BLPACK_VERIFIER_H */
