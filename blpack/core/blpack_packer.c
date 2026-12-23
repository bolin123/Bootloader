/**
 * @file    blpack_packer.c
 * @brief   打包主流程（方案 v1.0 §6 步骤 1~10）
 * @note    原子写 + 输出自检 + 三处 nodeId 交叉校验 + 失败清理半成品。
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "blpack_packer.h"
#include "blpack_crc.h"
#include "blpack_boot.h"
#include "blpack_verifier.h"
#include "blpack_receipt.h"
#include "blpack_util.h"

static void pack_cleanup(bpPackResult_t *res, int fwDone, int bootDone, int receiptDone)
{
    if (fwDone)      { (void)remove(res->fwPath); }
    if (bootDone)    { (void)remove(res->bootOut); }
    if (receiptDone) { (void)remove(res->receipt); }
}

bpStatus_t bp_pack(const bpPackOpt_t *opt, bpPackResult_t *res,
                    char *err, size_t errsz)
{
    const bpPlatformInfo_t *pi;
    bpBuf_t app = { NULL, 0U };
    uint8_t *padded = NULL;
    uint8_t *image = NULL;
    uint8_t head[BP_IMAGE_HEAD_SIZE];
    bpVerifyReport_t rep;
    char why[256];
    bpStatus_t st;
    size_t rawLen, paddedSize, imageLen;
    uint32_t fwCrc32;
    char nameFw[256];
    char nameBoot[256];
    uint8_t gotNode = 0U;
    int fwDone = 0, bootDone = 0, receiptDone = 0;

    if ((opt == NULL) || (res == NULL)) {
        bp_errf(err, errsz, "pack 参数为空");
        return BP_ERR_USAGE;
    }
    memset(res, 0, sizeof(*res));
    pi = bp_platform_info(opt->plat);
    if ((pi == NULL) || (opt->appPath == NULL) || (opt->outDir == NULL)) {
        bp_errf(err, errsz, "pack 参数不合法（平台 / app / outDir）");
        return BP_ERR_USAGE;
    }
    if (!bp_crc_self_test()) {
        bp_errf(err, errsz, "CRC 自检向量未通过，拒绝打包");
        return BP_ERR_CRC;
    }
    st = bp_meta_check(&opt->meta, err, errsz);
    if (st != BP_OK) {
        return st;
    }

    /* 1. 读 app.bin（上限含 8 B 补齐余量） */
    st = bp_file_read(opt->appPath, &app, (size_t)pi->appMax + BP_FW_ALIGN, err, errsz);
    if (st != BP_OK) {
        return st;
    }
    rawLen = app.len;
    if (rawLen == 0U) {
        bp_buf_free(&app);
        bp_errf(err, errsz, "APP bin 为空");
        return BP_ERR_INPUT;
    }

    /* 2. 补 0xFF 到 8 B 倍数 */
    paddedSize = ((rawLen + BP_FW_ALIGN - 1U) / BP_FW_ALIGN) * BP_FW_ALIGN;
    if (paddedSize > (size_t)pi->appMax) {
        bp_buf_free(&app);
        bp_errf(err, errsz, "补齐后 fwSize=%lu 超过 %s 的 APP 容量 %lu",
                (unsigned long)paddedSize, pi->key, (unsigned long)pi->appMax);
        return BP_ERR_INPUT;
    }
    padded = (uint8_t *)malloc(paddedSize);
    if (padded == NULL) {
        bp_buf_free(&app);
        bp_errf(err, errsz, "内存分配失败");
        return BP_ERR_INPUT;
    }
    memset(padded, (int)BP_FW_PAD_BYTE, paddedSize);
    memcpy(padded, app.data, rawLen);
    bp_buf_free(&app);

    /* 3. fwCrc32 不含头 */
    fwCrc32 = bp_crc32_calc(padded, paddedSize);

    /* 4. 组装 36 B 头（内部回填 headCrc） */
    bp_head_build(head, &opt->meta, (uint32_t)paddedSize, fwCrc32, pi->loadAddr);
    bp_head_unpack(head, &res->head);
    res->paddedSize = (uint32_t)paddedSize;

    /* 5. 产物命名 + 原子写 [头][bin] */
    (void)snprintf(nameFw, sizeof(nameFw),
                    "FW_DT%02u_N%u_v%u.%u_%08lX.bin",
                    (unsigned)opt->meta.devType, (unsigned)opt->meta.nodeId,
                    (unsigned)opt->meta.verMajor, (unsigned)opt->meta.verMinor,
                    (unsigned long)fwCrc32);
    st = bp_path_join(res->fwPath, sizeof(res->fwPath), opt->outDir, nameFw);
    if (st != BP_OK) {
        free(padded);
        bp_errf(err, errsz, "升级包输出路径过长");
        return BP_ERR_OUTPUT;
    }
    imageLen = BP_IMAGE_HEAD_SIZE + paddedSize;
    image = (uint8_t *)malloc(imageLen);
    if (image == NULL) {
        free(padded);
        bp_errf(err, errsz, "内存分配失败");
        return BP_ERR_INPUT;
    }
    memcpy(image, head, BP_IMAGE_HEAD_SIZE);
    memcpy(&image[BP_IMAGE_HEAD_SIZE], padded, paddedSize);
    free(padded);
    padded = NULL;

    st = bp_file_write_atomic(res->fwPath, image, imageLen, opt->force, err, errsz);
    free(image);
    image = NULL;
    if (st != BP_OK) {
        return st;
    }
    fwDone = 1;

    /* 6. 输出自检：与上位机 FirmwarePackage::load() 等价的校验链 */
    why[0] = '\0';
    st = bp_verify(res->fwPath, opt->plat, &rep, why, sizeof(why));
    if (st != BP_OK) {
        bp_errf(err, errsz, "产物回读校验失败：%s", why[0] != '\0' ? why : "未知");
        st = BP_ERR_VERIFY;
        goto fail;
    }

    /* 7. Boot 注入（可选）+ 8. 两处 nodeId 交叉校验 */
    if (opt->bootPath != NULL) {
        (void)snprintf(nameBoot, sizeof(nameBoot), "BL_%s_node%u.bin",
                       pi->key, (unsigned)opt->meta.nodeId);
        st = bp_path_join(res->bootOut, sizeof(res->bootOut), opt->outDir, nameBoot);
        if (st != BP_OK) {
            bp_errf(err, errsz, "Bootloader 产物路径过长");
            st = BP_ERR_OUTPUT;
            goto fail;
        }
        st = bp_boot_inject(opt->bootPath, res->bootOut, opt->plat,
                            opt->meta.nodeId, opt->force, err, errsz);
        if (st != BP_OK) {
            goto fail;
        }
        bootDone = 1;
        st = bp_boot_read_node(res->bootOut, opt->plat, &gotNode, err, errsz);
        if ((st != BP_OK) || (gotNode != opt->meta.nodeId) ||
            (res->head.nodeId != opt->meta.nodeId)) {
            bp_errf(err, errsz, "nodeId 三处不一致：包头=%u 镜像=%u 输入=%u",
                    (unsigned)res->head.nodeId, (unsigned)gotNode,
                    (unsigned)opt->meta.nodeId);
            st = BP_ERR_VERIFY;
            goto fail;
        }
    }

    /* 10. 回执 */
    st = bp_path_join(res->receipt, sizeof(res->receipt), opt->outDir, "_pack_receipt.txt");
    if (st != BP_OK) {
        bp_errf(err, errsz, "回执输出路径过长");
        st = BP_ERR_OUTPUT;
        goto fail;
    }
    st = bp_receipt_write(res->receipt, opt, res, opt->force, err, errsz);
    if (st != BP_OK) {
        goto fail;
    }
    receiptDone = 1;
    return BP_OK;

fail:
    pack_cleanup(res, fwDone, bootDone, receiptDone);
    return st;
}
