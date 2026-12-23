/**
 * @file    blpack_packer.h
 * @brief   一次打包 = 一机一套产物（升级包 + [Bootloader 镜像] + 回执）
 * @note    方案 v1.0 §6。原子写 + 输出自检 + 失败清理，任一防呆失败不产半成品。
 */
#ifndef BLPACK_PACKER_H
#define BLPACK_PACKER_H

#include <stdint.h>
#include "blpack_error.h"
#include "blpack_image.h"
#include "blpack_platform.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bpPlatform_t plat;
    bpMeta_t      meta;
    const char   *appPath;     /* fromelf --bin 产出的 APP bin */
    const char   *bootPath;    /* 可选，NULL 表示只生成升级包 */
    const char   *outDir;      /* 三件套同目录 */
    int           force;      /* 允许覆盖已存在产物 */
} bpPackOpt_t;

typedef struct {
    char     fwPath[1024];
    char     bootOut[1024];    /* 空串表示未生成 */
    char     receipt[1024];
    bpHead_t head;
    uint32_t paddedSize;
} bpPackResult_t;

bpStatus_t bp_pack(const bpPackOpt_t *opt, bpPackResult_t *res,
                    char *err, size_t errsz);

#ifdef __cplusplus
}
#endif

#endif /* BLPACK_PACKER_H */
