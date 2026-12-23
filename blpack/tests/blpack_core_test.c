/**
 * @file    blpack_core_test.c
 * @brief   blpack_core 自检（方案 v1.0 §9 P1 硬验收）
 * @note    纯 C99，与 core 一起用 -std=c99 -Wall -Wextra -Werror -pedantic 编译。
 *          用法：blpack_core_test.exe <临时工作目录>
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "blpack_error.h"
#include "blpack_crc.h"
#include "blpack_platform.h"
#include "blpack_image.h"
#include "blpack_packer.h"
#include "blpack_boot.h"
#include "blpack_verifier.h"
#include "blpack_merge.h"
#include "blpack_util.h"

static int s_pass, s_fail;

#define CHK(name, cond) do {                                                  \
        if (cond) { s_pass++; }                                                  \
        else { s_fail++; printf("FAIL: %s (line %d)\n", (name), __LINE__); }     \
    } while (0)

static char g_dir[512];
static char g_app[600], g_boot[600], g_out[600], g_pkg[800];

static void path(char *dst, size_t sz, const char *name)
{
    (void)snprintf(dst, sz, "%s/%s", g_dir, name);
}

static void make_file(const char *p, const uint8_t *data, size_t len)
{
    FILE *f = fopen(p, "wb");
    if (f == NULL) { printf("cannot create %s\n", p); exit(3); }
    if (len > 0U) { (void)fwrite(data, 1U, len, f); }
    fclose(f);
}

static void make_inputs(void)
{
    uint8_t app[100];
    uint8_t *boot;
    size_t i;

    for (i = 0U; i < sizeof(app); i++) {
        app[i] = (uint8_t)(i * 7U + 3U);
    }
    make_file(g_app, app, sizeof(app));

    boot = (uint8_t *)malloc(32UL * 1024UL);
    if (boot == NULL) { exit(3); }
    memset(boot, 0xFF, 32UL * 1024UL);
    /* 模拟少量 Bootloader 代码（前 32 B），注入区保持全 FF */
    for (i = 0U; i < 32U; i++) {
        boot[i] = (uint8_t)i;
    }
    make_file(g_boot, boot, 32UL * 1024UL);
    free(boot);
}

static bpMeta_t meta_default(void)
{
    bpMeta_t m;
    memset(&m, 0, sizeof(m));
    m.devType  = 5U;
    m.nodeId   = 3U;
    m.hwVer    = 2U;
    m.verMajor = 1U;
    m.verMinor = 2U;
    m.sn       = 0x1234UL;
    m.flags    = BP_FLAG_VALID;
    return m;
}

static void test_crc(void)
{
    static const uint8_t vec[] = { '1','2','3','4','5','6','7','8','9' };
    static const uint8_t abc[] = { 'a','b','c' };
    char err[256];

    CHK("crc self test", bp_crc_self_test());
    CHK("crc32 vector", bp_crc32_calc(vec, sizeof(vec)) == 0x0376E6E7UL);
    CHK("crc16 vector", bp_crc16_calc(vec, sizeof(vec)) == 0x29B1U);
    CHK("crc32 streaming", bp_crc32_update(BP_CRC32_INIT, abc, 3U) ==
                           bp_crc32_calc(abc, 3U));
    {
        uint32_t c = bp_crc32_update(BP_CRC32_INIT, abc, 1U);
        c = bp_crc32_update(c, abc + 1U, 2U);
        CHK("crc32 split update", c == bp_crc32_calc(abc, 3U));
    }
    (void)err;
}

static void test_platform(void)
{
    bpPlatform_t p;
    const bpPlatformInfo_t *i;

    CHK("parse f407vg", bp_platform_parse("f407vg", &p) && (p == BP_PLAT_F407VG));
    CHK("parse f103rc", bp_platform_parse("f103rc", &p) && (p == BP_PLAT_F103RC));
    CHK("parse bad", !bp_platform_parse("f429", &p));
    i = bp_platform_info(BP_PLAT_F407VG);
    CHK("f407 loadAddr", i->loadAddr == 0x08020000UL);
    CHK("f407 appMax", i->appMax == 384UL * 1024UL);
    CHK("f407 cfg addr", i->nodeCfgAddr == 0x08007FF8UL);
    CHK("f407 cfg off", bp_platform_cfg_offset(BP_PLAT_F407VG) == 0x7FF8UL);
    i = bp_platform_info(BP_PLAT_F103RC);
    CHK("f103 loadAddr", i->loadAddr == 0x0800A000UL);
    CHK("f103 appMax", i->appMax == 108UL * 1024UL);
    CHK("f103 cfg off", bp_platform_cfg_offset(BP_PLAT_F103RC) == 0x7FF8UL);
    CHK("cfg off = bootSize-8", bp_platform_cfg_offset(BP_PLAT_F407VG) ==
                                (32UL * 1024UL - BP_NODE_ID_CFG_SIZE));
    CHK("info none", bp_platform_info(BP_PLAT_COUNT) == NULL);
}

static void head_recalc_crc(uint8_t head[BP_IMAGE_HEAD_SIZE])
{
    bp_put_u16le(&head[BP_OFF_HEADCRC], 0U);
    bp_put_u16le(&head[BP_OFF_HEADCRC], bp_head_crc(head));
}

static void test_head(void)
{
    bpMeta_t m = meta_default();
    uint8_t head[BP_IMAGE_HEAD_SIZE];
    bpHead_t h;
    char err[256];

    bp_head_build(head, &m, 104UL, 0x76ED112BUL, 0x08020000UL);
    bp_head_unpack(head, &h);
    CHK("head magic", h.magic == BP_IMAGE_MAGIC);
    CHK("head headSize", h.headSize == BP_IMAGE_HEAD_SIZE);
    CHK("head fwSize", h.fwSize == 104UL);
    CHK("head fwCrc32", h.fwCrc32 == 0x76ED112BUL);
    CHK("head loadAddr", h.loadAddr == 0x08020000UL);
    CHK("head devType", h.devType == 5U);
    CHK("head nodeId", h.nodeId == 3U);
    CHK("head hwVer", h.hwVer == 2U);
    CHK("head verMajor", h.verMajor == 1U);
    CHK("head verMinor", h.verMinor == 2U);
    CHK("head reserved0 (偏移26 恒0)", h.reserved0 == 0U);
    CHK("head reserved", h.reserved == 0U);
    CHK("head sn", h.sn == 0x1234UL);
    CHK("head flags", h.flags == BP_FLAG_VALID);
    CHK("head headCrc", h.headCrc == bp_head_crc(head));
    CHK("head check ok", bp_head_check(head, BP_PLAT_F407VG, err, sizeof(err)) == BP_OK);
    CHK("head check wrong plat",
        bp_head_check(head, BP_PLAT_F103RC, err, sizeof(err)) == BP_ERR_META);
    {
        uint8_t bad[BP_IMAGE_HEAD_SIZE];
        memcpy(bad, head, sizeof(bad));
        bad[BP_OFF_MAGIC] ^= 0xFFU;
        CHK("head bad magic", bp_head_check(bad, BP_PLAT_F407VG, err, sizeof(err)) == BP_ERR_CRC);
        memcpy(bad, head, sizeof(bad));
        bad[BP_OFF_HEADCRC] ^= 0xFFU;
        CHK("head bad crc", bp_head_check(bad, BP_PLAT_F407VG, err, sizeof(err)) == BP_ERR_CRC);
        memcpy(bad, head, sizeof(bad));
        bp_put_u32le(&bad[BP_OFF_FWSIZE], 104UL + 1UL);
        head_recalc_crc(bad);
        CHK("head unaligned fwSize",
            bp_head_check(bad, BP_PLAT_F407VG, err, sizeof(err)) == BP_ERR_CRC);
        memcpy(bad, head, sizeof(bad));
        bp_put_u32le(&bad[BP_OFF_FWSIZE], 384UL * 1024UL + 8UL);
        head_recalc_crc(bad);
        CHK("head oversize fwSize",
            bp_head_check(bad, BP_PLAT_F407VG, err, sizeof(err)) == BP_ERR_INPUT);
        memcpy(bad, head, sizeof(bad));
        bad[BP_OFF_NODEID] = 9U;
        head_recalc_crc(bad);
        CHK("head nodeId 9", bp_head_check(bad, BP_PLAT_F407VG, err, sizeof(err)) == BP_ERR_META);
        memcpy(bad, head, sizeof(bad));
        bp_put_u16le(&bad[BP_OFF_DEVTYPE], 0U);
        head_recalc_crc(bad);
        CHK("head devType 0 通配", bp_head_check(bad, BP_PLAT_F407VG, err, sizeof(err)) == BP_OK);
        memcpy(bad, head, sizeof(bad));
        bp_put_u16le(&bad[BP_OFF_DEVTYPE], 13U);
        head_recalc_crc(bad);
        CHK("head devType 13", bp_head_check(bad, BP_PLAT_F407VG, err, sizeof(err)) == BP_ERR_META);
        memcpy(bad, head, sizeof(bad));
        bp_put_u32le(&bad[BP_OFF_FLAGS], BP_FLAG_VALID | BP_FLAG_SIGNED);
        head_recalc_crc(bad);
        CHK("head signed flag", bp_head_check(bad, BP_PLAT_F407VG, err, sizeof(err)) == BP_ERR_META);
    }
}

static void test_meta(void)
{
    bpMeta_t m;
    char err[256];

    m = meta_default();
    CHK("meta ok", bp_meta_check(&m, err, sizeof(err)) == BP_OK);
    m.nodeId = 0U;
    CHK("meta nodeId 0", bp_meta_check(&m, err, sizeof(err)) == BP_ERR_META);
    m = meta_default(); m.nodeId = 9U;
    CHK("meta nodeId 9", bp_meta_check(&m, err, sizeof(err)) == BP_ERR_META);
    m = meta_default(); m.devType = 0U;
    CHK("meta devType 0 通配", bp_meta_check(&m, err, sizeof(err)) == BP_OK);
    m = meta_default(); m.devType = 12U;
    CHK("meta devType 12 上界", bp_meta_check(&m, err, sizeof(err)) == BP_OK);
    m = meta_default(); m.devType = 13U;
    CHK("meta devType 13", bp_meta_check(&m, err, sizeof(err)) == BP_ERR_META);
    m = meta_default(); m.flags |= BP_FLAG_SIGNED;
    CHK("meta signed", bp_meta_check(&m, err, sizeof(err)) == BP_ERR_META);
    m = meta_default(); m.flags = 0U;
    CHK("meta no valid", bp_meta_check(&m, err, sizeof(err)) == BP_ERR_META);
}

static void test_pack(void)
{
    bpPackOpt_t opt;
    bpPackResult_t res;
    bpVerifyReport_t rep;
    bpBuf_t pkg;
    char err[512];
    uint8_t node;
    bpStatus_t st;

    memset(&opt, 0, sizeof(opt));
    opt.plat    = BP_PLAT_F407VG;
    opt.meta    = meta_default();
    opt.appPath = g_app;
    opt.bootPath= g_boot;
    opt.outDir  = g_out;
    opt.force   = 1;

    st = bp_pack(&opt, &res, err, sizeof(err));
    if (st != BP_OK) { printf("pack failed: %s\n", err); }
    CHK("pack ok", st == BP_OK);
    if (st != BP_OK) { return; }

    CHK("fw name", strstr(res.fwPath, "FW_DT05_N3_v1.2_") != NULL);
    CHK("boot name", strstr(res.bootOut, "BL_f407vg_node3.bin") != NULL);
    CHK("receipt name", strstr(res.receipt, "_pack_receipt.txt") != NULL);
    CHK("padded 104", res.paddedSize == 104UL);
    CHK("head nodeId", res.head.nodeId == 3U);
    CHK("head loadAddr", res.head.loadAddr == 0x08020000UL);
    (void)snprintf(g_pkg, sizeof(g_pkg), "%s", res.fwPath);

    CHK("verify ok", bp_verify(res.fwPath, BP_PLAT_F407VG, &rep, err, sizeof(err)) == BP_OK);
    CHK("verify fileSize", rep.fileSize == BP_IMAGE_HEAD_SIZE + 104UL);
    CHK("verify crc recalc", rep.fwCrcRecalc == res.head.fwCrc32);
    CHK("verify headcrc recalc", rep.headCrcRecalc == res.head.headCrc);

    st = bp_boot_read_node(res.bootOut, BP_PLAT_F407VG, &node, err, sizeof(err));
    CHK("boot read node", (st == BP_OK) && (node == 3U));
    CHK("nodeId cross", node == res.head.nodeId);

    /* 补齐尾部 4 B 为 0xFF（100 -> 104） */
    st = bp_file_read(res.fwPath, &pkg, 0U, err, sizeof(err));
    CHK("pkg readable", st == BP_OK);
    if (st == BP_OK) {
        CHK("pad bytes", (pkg.data[36U + 100U] == 0xFFU) &&
                        (pkg.data[36U + 103U] == 0xFFU));
        /* 固件数据前 100 B 与输入一致 */
        {
            bpBuf_t app;
            st = bp_file_read(g_app, &app, 0U, err, sizeof(err));
            CHK("app readable", (st == BP_OK) &&
                                (memcmp(&pkg.data[BP_IMAGE_HEAD_SIZE], app.data, 100U) == 0));
            bp_buf_free(&app);
        }
        /* 篡改固件 → CRC 失败 */
        {
            uint8_t *save = (uint8_t *)malloc(pkg.len);
            memcpy(save, pkg.data, pkg.len);
            pkg.data[BP_IMAGE_HEAD_SIZE + 10U] ^= 0xFFU;
            st = bp_file_write_atomic(res.fwPath, pkg.data, pkg.len, 1, err, sizeof(err));
            CHK("tamper write", st == BP_OK);
            CHK("tamper detected", bp_verify(res.fwPath, BP_PLAT_F407VG, &rep,
                                             err, sizeof(err)) == BP_ERR_CRC);
            st = bp_file_write_atomic(res.fwPath, save, pkg.len, 1, err, sizeof(err));
            CHK("restore", st == BP_OK);
            memcpy(pkg.data, save, pkg.len);   /* 同步内存副本，后续用例基于同一份数据 */
            free(save);
        }
        /* 篡改 headCrc → 头校验失败 */
        {
            pkg.data[BP_OFF_HEADCRC] ^= 0xFFU;
            st = bp_file_write_atomic(res.fwPath, pkg.data, pkg.len, 1, err, sizeof(err));
            CHK("head tamper write", st == BP_OK);
            CHK("head tamper detected", bp_verify(res.fwPath, BP_PLAT_F407VG, &rep,
                                                   err, sizeof(err)) == BP_ERR_CRC);
            pkg.data[BP_OFF_HEADCRC] ^= 0xFFU;
            (void)bp_file_write_atomic(res.fwPath, pkg.data, pkg.len, 1, err, sizeof(err));
        }
        bp_buf_free(&pkg);
    }
    CHK("verify restored", bp_verify(res.fwPath, BP_PLAT_F407VG, &rep,
                                      err, sizeof(err)) == BP_OK);
}

static void test_guards(void)
{
    bpPackOpt_t opt;
    bpPackResult_t res;
    char err[512];
    bpStatus_t st;

    memset(&opt, 0, sizeof(opt));
    opt.plat = BP_PLAT_F407VG;
    opt.meta = meta_default();
    opt.appPath = g_app;
    opt.outDir = g_out;
    opt.force = 0;   /* 产物已存在 → 应拒绝且不覆盖 */

    st = bp_pack(&opt, &res, err, sizeof(err));
    CHK("no-force refuses existing", st == BP_ERR_OUTPUT);
    {
        bpVerifyReport_t rep;
        CHK("no-force original intact", bp_verify(g_pkg, BP_PLAT_F407VG, &rep,
                                                  err, sizeof(err)) == BP_OK);
    }

    /* 元数据反例：nodeId=9，力覆盖也不应产出 */
    opt.meta.nodeId = 9U;
    opt.force = 1;
    st = bp_pack(&opt, &res, err, sizeof(err));
    CHK("meta guard rejects", st == BP_ERR_META);

    /* 注入区被占用 */
    {
        bpBuf_t b;
        char conflict[600], injectOut[600];
        st = bp_file_read(g_boot, &b, 0U, err, sizeof(err));
        CHK("boot read", st == BP_OK);
        if (st == BP_OK) {
            b.data[0x7FF8UL] = 0x00U;
            path(conflict, sizeof(conflict), "boot_conflict.bin");
            path(injectOut, sizeof(injectOut), "boot_conflict_out.bin");
            make_file(conflict, b.data, b.len);
            st = bp_boot_inject(conflict, injectOut, BP_PLAT_F407VG,
                                3U, 1, err, sizeof(err));
            CHK("inject area occupied", st == BP_ERR_INJECT);
            bp_buf_free(&b);
        }
    }

    /* boot bin 长度 != bootSize */
    st = bp_boot_inject(g_app, g_boot, BP_PLAT_F407VG, 3U, 1, err, sizeof(err));
    CHK("boot wrong size", st == BP_ERR_INPUT);

    /* 非法平台 */
    CHK("bad platform", bp_platform_info(BP_PLAT_NONE) == NULL);
}

/** 生产烧录合并镜像（boot + APP_INFO A/B 槽头 + APP 区）自检 */
static void test_merge(void)
{
    bpGeom_t g;
    bpMergeOpt_t opt;
    bpMergeResult_t res;
    bpMergeReport_t rep;
    bpBuf_t img;
    char err[512];
    char pMerged[800], pFull[800], pBad[800];
    FILE *probe;
    bpStatus_t st;

    bp_merge_geometry(BP_PLAT_F407VG, &g);
    CHK("merge geom boot", g.bootSize == 32768UL);
    CHK("merge geom appInfoBase", g.appInfoBase == 0x8000UL);
    CHK("merge geom appInfoSize", g.appInfoSize == 0x4000UL);
    CHK("merge geom slotSize", g.slotSize == 0x2000UL);
    CHK("merge geom slotA", g.slotA == 0x8000UL);
    CHK("merge geom slotB", g.slotB == 0xA000UL);
    CHK("merge geom appOffset", g.appOffset == 0x20000UL);
    CHK("merge geom appMax", g.appMax == 393216UL);
    CHK("merge geom imageMin", g.imageMin == 0x80000UL);
    CHK("merge geom cfgOffset", g.cfgOffset == 0x7FF8UL);

    path(pMerged, sizeof(pMerged), "out/MERGE_node3.bin");
    path(pFull, sizeof(pFull), "out/MERGE_full.bin");
    path(pBad, sizeof(pBad), "out/MERGE_bad.bin");
    (void)remove(pBad);

    /* ---- 1. 裸 APP bin ---- */
    memset(&opt, 0, sizeof(opt));
    opt.plat      = BP_PLAT_F407VG;
    opt.nodeId    = 3U;
    opt.meta      = meta_default();
    opt.metaGiven = 1;
    opt.bootPath  = g_boot;
    opt.appPath   = g_app;
    opt.outPath   = pMerged;
    opt.force     = 1;
    st = bp_merge(&opt, &res, err, sizeof(err));
    if (st != BP_OK) { printf("merge: %s\n", err); }
    CHK("merge ok", st == BP_OK);
    if (st != BP_OK) { return; }
    CHK("merge imageSize", res.imageSize == 0x80000UL);
    CHK("merge fwSize", res.fwSize == 104UL);
    CHK("merge nodeId", res.nodeId == 3U);
    CHK("merge receipt name",
        strstr(res.receipt, "MERGE_node3_receipt.txt") != NULL);
    CHK("merge fromPackage=0", res.fromPackage == 0);
    CHK("merge head devType", res.head.devType == 5U);
    CHK("merge head loadAddr", res.head.loadAddr == 0x08020000UL);
    CHK("merge self verify",
        bp_merge_verify(pMerged, BP_PLAT_F407VG, 3U, &rep,
                       err, sizeof(err)) == BP_OK);
    CHK("merge rep nodeId", rep.nodeId == 3U);
    CHK("merge rep slots",
        (rep.geom.slotA == 0x8000UL) && (rep.geom.slotB == 0xA000UL));

    st = bp_file_read(pMerged, &img, 0U, err, sizeof(err));
    CHK("merge image readable", st == BP_OK);
    if (st == BP_OK) {
        CHK("boot code intact", (img.data[0] == 0U) && (img.data[31] == 31U));
        CHK("boot cfg magic",
            bp_get_u32le(&img.data[0x7FF8U]) == BP_NODE_ID_MAGIC);
        CHK("boot cfg node", img.data[0x7FF8U + 4U] == 3U);
        CHK("boot cfg tail ff",
            (img.data[0x7FF8U + 5U] == 0xFFU) &&
            (img.data[0x7FF8U + 6U] == 0xFFU) &&
            (img.data[0x7FF8U + 7U] == 0xFFU));
        CHK("A=B slot head",
            memcmp(&img.data[0x8000U], &img.data[0xA000U],
                  BP_IMAGE_HEAD_SIZE) == 0);
        CHK("A head magic",
            bp_get_u32le(&img.data[0x8000U]) == BP_IMAGE_MAGIC);
        CHK("A head headCrc",
            bp_head_crc(&img.data[0x8000U]) ==
            bp_get_u16le(&img.data[0x8000U + BP_OFF_HEADCRC]));
        CHK("A head nodeId", img.data[0x8000U + BP_OFF_NODEID] == 3U);
        CHK("APP_INFO hole ff",
            (img.data[0x8000U + 36U] == 0xFFU) &&
            (img.data[0xA000U + 36U] == 0xFFU));
        CHK("APP data first", img.data[0x20000U] == 3U);
        CHK("APP pad ff",
            (img.data[0x20000U + 100U] == 0xFFU) &&
            (img.data[0x20000U + 103U] == 0xFFU));
        CHK("APP tail ff", img.data[0x7FFFFU] == 0xFFU);

        /* 篡改 A 槽头 → 回读校验必须拒绝 */
        img.data[0x8000U + BP_OFF_DEVTYPE] ^= 0xFFU;
        CHK("tamper write",
            bp_file_write_atomic(pMerged, img.data, img.len, 1, err, sizeof(err)) == BP_OK);
        CHK("tamper head detected",
            bp_merge_verify(pMerged, BP_PLAT_F407VG, 3U, &rep,
                           err, sizeof(err)) != BP_OK);
        img.data[0x8000U + BP_OFF_DEVTYPE] ^= 0xFFU;
        CHK("restore write",
            bp_file_write_atomic(pMerged, img.data, img.len, 1, err, sizeof(err)) == BP_OK);
        CHK("merge restored",
            bp_merge_verify(pMerged, BP_PLAT_F407VG, 3U, &rep,
                           err, sizeof(err)) == BP_OK);
        bp_buf_free(&img);
    }

    /* ---- 2. 升级包输入 + 整片 Flash ---- */
    opt.metaGiven = 0;
    opt.appPath   = g_pkg;
    opt.outPath   = pFull;
    opt.fullChip  = 1;
    opt.force     = 1;
    st = bp_merge(&opt, &res, err, sizeof(err));
    if (st != BP_OK) { printf("merge full: %s\n", err); }
    CHK("merge from package ok", st == BP_OK);
    if (st == BP_OK) {
        CHK("merge full size", res.imageSize == 0x100000UL);
        CHK("merge full fromPackage", res.fromPackage != 0);
        CHK("merge head from pkg",
            (res.head.devType == 5U) && (res.head.verMajor == 1U) &&
            (res.head.verMinor == 2U) && (res.head.sn == 0x1234UL));
        CHK("merge full verify",
            bp_merge_verify(pFull, BP_PLAT_F407VG, 3U, &rep,
                           err, sizeof(err)) == BP_OK);
    }
    CHK("merge expect node mismatch",
        bp_merge_verify(pFull, BP_PLAT_F407VG, 7U, &rep,
                        err, sizeof(err)) == BP_ERR_META);

    /* ---- 3. 防呆与不产半成品 ---- */
    opt.metaGiven = 0;
    opt.appPath   = g_app;
    opt.outPath   = pBad;
    opt.fullChip  = 0;
    opt.force     = 1;
    CHK("bare app needs meta",
        bp_merge(&opt, &res, err, sizeof(err)) == BP_ERR_USAGE);
    probe = fopen(pBad, "rb");
    CHK("usage error no artifact", probe == NULL);
    if (probe != NULL) { fclose(probe); }

    opt.metaGiven = 1;
    opt.appPath   = g_pkg;
    opt.nodeId    = 5U;
    CHK("package nodeId mismatch",
        bp_merge(&opt, &res, err, sizeof(err)) == BP_ERR_META);
    opt.nodeId    = 3U;
    opt.appPath   = "no_such_app.bin";
    CHK("app missing", bp_merge(&opt, &res, err, sizeof(err)) == BP_ERR_INPUT);
    opt.appPath   = g_app;
    opt.outPath   = pMerged;
    opt.force     = 0;
    CHK("no-force overwrite rejected",
        bp_merge(&opt, &res, err, sizeof(err)) == BP_ERR_OUTPUT);
    probe = fopen(pBad, "rb");
    CHK("still no artifact", probe == NULL);
    if (probe != NULL) { fclose(probe); }
}

static void test_f103(void)
{
    char out103[600], app103[600], boot103[600];
    bpPackOpt_t opt;
    bpPackResult_t res;
    char err[512];
    uint8_t *boot;
    bpStatus_t st;

    path(out103, sizeof(out103), "out_f103");
    path(app103, sizeof(app103), "app103.bin");
    path(boot103, sizeof(boot103), "boot103.bin");
    /* 造 32 KB 全 FF 的 F103 bootloader bin */
    boot = (uint8_t *)malloc(32UL * 1024UL);
    if (boot == NULL) { return; }
    memset(boot, 0xFF, 32UL * 1024UL);
    make_file(boot103, boot, 32UL * 1024UL);
    free(boot);
    {
        uint8_t a[33];
        size_t i;
        for (i = 0U; i < sizeof(a); i++) { a[i] = (uint8_t)(i + 1U); }
        make_file(app103, a, sizeof(a));
    }
    /* out_f103 目录由运行脚本预建 */
    memset(&opt, 0, sizeof(opt));
    opt.plat = BP_PLAT_F103RC;
    opt.meta = meta_default();
    opt.meta.nodeId = 8U;
    opt.appPath = app103;
    opt.bootPath = boot103;
    opt.outDir = out103;
    opt.force = 1;
    st = bp_pack(&opt, &res, err, sizeof(err));
    if (st != BP_OK) { printf("f103 pack: %s\n", err); }
    CHK("f103 pack ok", st == BP_OK);
    if (st == BP_OK) {
        CHK("f103 loadAddr", res.head.loadAddr == 0x0800A000UL);
        CHK("f103 padded 40", res.paddedSize == 40UL);
        CHK("f103 boot name", strstr(res.bootOut, "BL_f103rc_node8.bin") != NULL);
        {
            bpVerifyReport_t rep;
            CHK("f103 verify ok", bp_verify(res.fwPath, BP_PLAT_F103RC, &rep,
                                            err, sizeof(err)) == BP_OK);
        }
    }
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        printf("usage: blpack_core_test <workdir>\n");
        return 2;
    }
    (void)snprintf(g_dir, sizeof(g_dir), "%s", argv[1]);
    path(g_app, sizeof(g_app), "app.bin");
    path(g_boot, sizeof(g_boot), "boot.bin");
    path(g_out, sizeof(g_out), "out");
    make_inputs();

    test_crc();
    test_platform();
    test_head();
    test_meta();
    test_pack();
    test_guards();
    test_merge();
    test_f103();

    printf("\nblpack_core_test: %d PASS, %d FAIL\n", s_pass, s_fail);
    return (s_fail == 0) ? 0 : 1;
}
