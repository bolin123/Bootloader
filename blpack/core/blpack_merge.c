/**
 * @file    blpack_merge.c
 * @brief   生产烧录合并镜像实现（Boot + APP_INFO A/B 槽头 + APP 区）
 * @note    纯 C99。布局由 blpack_platform.c 参数推导；CRC 与 MCU/上位机同源。
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "blpack_merge.h"
#include "blpack_crc.h"
#include "blpack_boot.h"
#include "blpack_verifier.h"
#include "blpack_util.h"


static bool region_all_ff(const uint8_t *p, uint32_t len)
{
    uint32_t i;
    for (i = 0U; i < len; i++) {
        if (p[i] != (uint8_t)BP_FW_PAD_BYTE) {
            return false;
        }
    }
    return true;
}

void bp_merge_geometry(bpPlatform_t plat, bpGeom_t *g)
{
    const bpPlatformInfo_t *pi = bp_platform_info(plat);

    if ((pi == NULL) || (g == NULL)) {
        return;
    }
    memset(g, 0, sizeof(*g));
    g->flashSize   = pi->flashSize;
    g->bootSize    = pi->bootSize;
    /* APP_INFO 位置/大小必须取平台表显式值：v1.5 布局中 BOOT 末到 APP 首之间
       还夹着 OTA_INFO(S3) 与预留(S4)，不能再由 appOffset - bootSize 推导，
       否则 slotB 会被算到预留扇区里、固件永远读不到 B 槽头。 */
    g->appInfoBase = pi->appInfoOffset;
    g->appInfoSize = pi->appInfoSize;
    g->slotSize    = g->appInfoSize / 2U;
    g->slotA       = g->appInfoBase;
    g->slotB       = g->appInfoBase + g->slotSize;
    g->appOffset   = pi->loadAddr - pi->flashBase;
    g->appMax      = pi->appMax;
    g->imageMin    = g->appOffset + g->appMax;
    g->cfgOffset   = g->bootSize - BP_NODE_ID_CFG_SIZE;
}

/** 取路径的目录部分（不含末尾分隔符）；无目录时返回 "." */
static void path_dir(const char *path, char *dst, size_t dstsz)
{
    const char *slash;
    const char *bslash;
    const char *p;
    size_t n;

    if ((path == NULL) || (dst == NULL) || (dstsz == 0U)) {
        return;
    }
    slash = strrchr(path, '/');
    bslash = strrchr(path, '\\');
    p = (slash > bslash) ? slash : bslash;
    if (p == NULL) {
        (void)snprintf(dst, dstsz, ".");
        return;
    }
    n = (size_t)(p - path);
    if (n == 0U) {
        (void)snprintf(dst, dstsz, "%c", path[0]);   /* 根目录 "/" 或 "\" */
        return;
    }
    if (n >= dstsz) {
        n = dstsz - 1U;
    }
    memcpy(dst, path, n);
    dst[n] = '\0';
}

/** 解析 APP 输入：裸 bin 或已有升级包；返回固件数据、长度、CRC 与最终 meta */
static bpStatus_t merge_load_app(const bpMergeOpt_t *opt, const bpGeom_t *g,
                                 bpMeta_t *meta, uint8_t **fwOut,
                                 uint32_t *fwSize, uint32_t *fwCrc,
                                 int *fromPkg, char *err, size_t errsz)
{
    bpVerifyReport_t rep;
    bpBuf_t in = { NULL, 0U };
    uint8_t *fw = NULL;
    uint32_t size;
    uint32_t crc;
    bpStatus_t st;

    *fwOut = NULL;
    *fromPkg = 0;
    st = bp_file_read(opt->appPath, &in, g->flashSize + BP_IMAGE_HEAD_SIZE, err, errsz);
    if (st != BP_OK) {
        return st;
    }
    if (in.len == 0U) {
        bp_buf_free(&in);
        bp_errf(err, errsz, "APP 输入为空");
        return BP_ERR_INPUT;
    }

    if ((in.len >= BP_IMAGE_HEAD_SIZE) &&
        (bp_get_u32le(in.data) == BP_IMAGE_MAGIC)) {
        /* ---- 已有升级包：包头即 APP_INFO 头的来源 ---- */
        st = bp_verify(opt->appPath, opt->plat, &rep, err, errsz);
        if (st != BP_OK) {
            bp_buf_free(&in);
            return st;
        }
        if (rep.head.nodeId != opt->nodeId) {
            bp_buf_free(&in);
            bp_errf(err, errsz,
                    "升级包 nodeId=%u 与 --node %u 不一致（一机一包，勿混用）",
                    (unsigned)rep.head.nodeId, (unsigned)opt->nodeId);
            return BP_ERR_META;
        }
        if (in.len != (size_t)(BP_IMAGE_HEAD_SIZE + rep.head.fwSize)) {
            bp_buf_free(&in);
            bp_errf(err, errsz, "升级包长度 %lu != 36 + fwSize %lu",
                    (unsigned long)in.len, (unsigned long)rep.head.fwSize);
            return BP_ERR_CRC;
        }
        size = rep.head.fwSize;
        crc  = rep.head.fwCrc32;
        fw   = (uint8_t *)malloc((size_t)size);
        if (fw == NULL) {
            bp_buf_free(&in);
            bp_errf(err, errsz, "内存分配失败");
            return BP_ERR_INPUT;
        }
        memcpy(fw, in.data + BP_IMAGE_HEAD_SIZE, (size_t)size);
        bp_buf_free(&in);
        *fromPkg = 1;

        meta->devType  = rep.head.devType;
        meta->verMajor = rep.head.verMajor;
        meta->verMinor = rep.head.verMinor;
        meta->hwVer    = rep.head.hwVer;
        meta->sn       = rep.head.sn;
        meta->flags    = rep.head.flags;
        if (opt->metaGiven != 0) {
            if ((meta->devType != opt->meta.devType) ||
                (meta->verMajor != opt->meta.verMajor) ||
                (meta->verMinor != opt->meta.verMinor)) {
                free(fw);
                bp_errf(err, errsz,
                        "表单 devType/ver 与升级包头不一致（包内 %u/%u.%u），请核对或省略表单值",
                        (unsigned)meta->devType, (unsigned)meta->verMajor,
                        (unsigned)meta->verMinor);
                return BP_ERR_META;
            }
        }
    } else {
        /* ---- 裸 APP bin：补 0xFF 到 8 B 倍数，元数据必须来自表单 ---- */
        if (opt->metaGiven == 0) {
            bp_buf_free(&in);
            bp_errf(err, errsz,
                    "APP 输入为裸 bin，需显式提供 --devtype 与 --ver（或改传已有升级包）");
            return BP_ERR_USAGE;
        }
        size = ((uint32_t)in.len + BP_FW_ALIGN - 1U) / BP_FW_ALIGN * BP_FW_ALIGN;
        if (size == 0U) {
            bp_buf_free(&in);
            bp_errf(err, errsz, "APP bin 为空");
            return BP_ERR_INPUT;
        }
        if (size > g->appMax) {
            bp_buf_free(&in);
            bp_errf(err, errsz, "补齐后 fwSize=%lu 超过 APP 容量 %lu",
                    (unsigned long)size, (unsigned long)g->appMax);
            return BP_ERR_INPUT;
        }
        fw = (uint8_t *)malloc((size_t)size);
        if (fw == NULL) {
            bp_buf_free(&in);
            bp_errf(err, errsz, "内存分配失败");
            return BP_ERR_INPUT;
        }
        memset(fw, (int)BP_FW_PAD_BYTE, (size_t)size);
        memcpy(fw, in.data, in.len);
        bp_buf_free(&in);
        crc = bp_crc32_calc(fw, (size_t)size);
        *meta = opt->meta;
    }

    meta->nodeId = opt->nodeId;
    meta->flags  = (uint32_t)BP_FLAG_VALID;   /* A/B 槽头必须是有效头 */
    st = bp_meta_check(meta, err, errsz);
    if (st != BP_OK) {
        free(fw);
        return st;
    }
    if (bp_crc32_calc(fw, (size_t)size) != crc) {
        free(fw);
        bp_errf(err, errsz, "APP 数据 CRC32 重算不一致");
        return BP_ERR_CRC;
    }
    *fwOut  = fw;
    *fwSize = size;
    *fwCrc  = crc;
    return BP_OK;
}

bpStatus_t bp_merge_verify(const char *path, bpPlatform_t plat,
                           uint8_t nodeIdExpect, bpMergeReport_t *rep,
                           char *err, size_t errsz)
{
    const bpPlatformInfo_t *pi = bp_platform_info(plat);
    bpGeom_t g;
    bpBuf_t in = { NULL, 0U };
    bpHead_t headA, headB;
    uint8_t head[BP_IMAGE_HEAD_SIZE];
    uint32_t i;
    uint8_t nodeBoot;
    bpStatus_t st;

    if ((pi == NULL) || (path == NULL) || (rep == NULL)) {
        bp_errf(err, errsz, "merge-verify 参数不合法");
        return BP_ERR_USAGE;
    }
    bp_merge_geometry(plat, &g);
    st = bp_file_read(path, &in, g.flashSize + 1U, err, errsz);
    if (st != BP_OK) {
        return st;
    }
    if ((in.len != (size_t)g.imageMin) && (in.len != (size_t)g.flashSize)) {
        bp_buf_free(&in);
        bp_errf(err, errsz, "合并镜像长度 %lu 非法，应为 %lu(默认) 或 %lu(整片)",
                (unsigned long)in.len, (unsigned long)g.imageMin,
                (unsigned long)g.flashSize);
        return BP_ERR_CRC;
    }

    /* 1. Boot 注入区 */
    if (bp_get_u32le(&in.data[g.cfgOffset]) != BP_NODE_ID_MAGIC) {
        bp_buf_free(&in);
        bp_errf(err, errsz, "offset 0x%04lX 处 magic 不是 'BLND'",
                (unsigned long)g.cfgOffset);
        return BP_ERR_INJECT;
    }
    nodeBoot = in.data[g.cfgOffset + 4U];
    if ((nodeBoot < BP_NODE_ID_MIN) || (nodeBoot > BP_NODE_ID_MAX)) {
        bp_buf_free(&in);
        bp_errf(err, errsz, "Boot 注入区 nodeId=%u 越界", (unsigned)nodeBoot);
        return BP_ERR_META;
    }
    if ((nodeIdExpect != 0U) && (nodeBoot != nodeIdExpect)) {
        bp_buf_free(&in);
        bp_errf(err, errsz, "Boot 注入区 nodeId=%u 与期望 %u 不符",
                (unsigned)nodeBoot, (unsigned)nodeIdExpect);
        return BP_ERR_META;
    }

    /* 2. A/B 槽 36 B 头 */
    memcpy(head, &in.data[g.slotA], sizeof(head));
    st = bp_head_check(head, plat, err, errsz);
    if (st != BP_OK) {
        bp_buf_free(&in);
        return st;
    }
    bp_head_unpack(head, &headA);
    if (memcmp(head, &in.data[g.slotB], sizeof(head)) != 0) {
        bp_buf_free(&in);
        bp_errf(err, errsz, "A/B 槽头不一致");
        return BP_ERR_VERIFY;
    }
    bp_head_unpack(&in.data[g.slotB], &headB);
    if (headA.nodeId != nodeBoot) {
        bp_buf_free(&in);
        bp_errf(err, errsz, "APP_INFO 头 nodeId=%u 与 Boot 注入区 %u 不一致",
                (unsigned)headA.nodeId, (unsigned)nodeBoot);
        return BP_ERR_VERIFY;
    }

    /* 3. APP 区数据 CRC32 */
    if (bp_crc32_calc(&in.data[g.appOffset], (size_t)headA.fwSize) != headA.fwCrc32) {
        bp_buf_free(&in);
        bp_errf(err, errsz, "APP 区 CRC32 重算与头不符");
        return BP_ERR_CRC;
    }

    /* 4. 空洞区必须保持擦除态（全 0xFF），防止镜像被污染 */
    for (i = g.appInfoBase; i < g.appOffset; i++) {
        if ((i >= g.slotA) && (i < g.slotA + BP_IMAGE_HEAD_SIZE)) { continue; }
        if ((i >= g.slotB) && (i < g.slotB + BP_IMAGE_HEAD_SIZE)) { continue; }
        if (in.data[i] != (uint8_t)BP_FW_PAD_BYTE) {
            bp_buf_free(&in);
            bp_errf(err, errsz, "信息/预留区空洞 offset 0x%04lX 非 0xFF",
                    (unsigned long)i);
            return BP_ERR_VERIFY;
        }
    }
    if (!region_all_ff(&in.data[g.appOffset + headA.fwSize],
                       g.appMax - headA.fwSize)) {
        bp_buf_free(&in);
        bp_errf(err, errsz, "APP 区尾段非全 0xFF");
        return BP_ERR_VERIFY;
    }
    if ((in.len > (size_t)g.imageMin) &&
        !region_all_ff(&in.data[g.imageMin],
                       (uint32_t)in.len - g.imageMin)) {
        bp_buf_free(&in);
        bp_errf(err, errsz, "OTA / OTA_INFO 区非全 0xFF");
        return BP_ERR_VERIFY;
    }

    memset(rep, 0, sizeof(*rep));
    (void)snprintf(rep->path, sizeof(rep->path), "%s", path);
    rep->imageSize      = (uint32_t)in.len;
    rep->bootCrc32      = bp_crc32_calc(in.data, (size_t)g.bootSize);
    rep->fwCrcRecalc    = headA.fwCrc32;
    rep->headCrcRecalc  = bp_head_crc(head);
    rep->nodeId         = nodeBoot;
    rep->head           = headA;
    rep->geom           = g;
    (void)headB;
    bp_buf_free(&in);
    return BP_OK;
}

/** 由镜像路径取「去扩展名」的文件名，用于生成同目录、不互相覆盖的回执名 */
static void path_base_noext(const char *path, char *dst, size_t dstsz)
{
    const char *slash;
    const char *bslash;
    const char *base;
    const char *dot;
    size_t n;

    slash = strrchr(path, '/');
    bslash = strrchr(path, '\\');
    base = (slash > bslash) ? slash : bslash;
    base = (base != NULL) ? (base + 1) : path;
    dot = strrchr(base, '.');
    n = (dot != NULL) ? (size_t)(dot - base) : strlen(base);
    if (n >= dstsz) {
        n = dstsz - 1U;
    }
    memcpy(dst, base, n);
    dst[n] = '\0';
}

/** 生产留档回执（与合并镜像同目录，文件名 <镜像名>_receipt.txt） */
static bpStatus_t merge_receipt_write(const char *outPath, const bpMergeOpt_t *opt,
                                       const bpMergeResult_t *res, int force,
                                       char *receiptPath, size_t receiptPathSz,
                                       char *err, size_t errsz)
{
    char text[4096];
    char stamp[64];
    char path[1024];
    char name[512];
    const bpPlatformInfo_t *pi = bp_platform_info(opt->plat);
    const bpGeom_t *g = &res->geom;
    time_t now;
    struct tm *t;
    size_t used = 0U;
    int n;

    {
        char dir[1024];
        char baseNoExt[512];
        path_base_noext(outPath, baseNoExt, sizeof(baseNoExt));
        (void)snprintf(name, sizeof(name), "%s_receipt.txt", baseNoExt);
        path_dir(outPath, dir, sizeof(dir));
        if (bp_path_join(path, sizeof(path), dir, name) != BP_OK) {
            bp_errf(err, errsz, "回执路径过长");
            return BP_ERR_OUTPUT;
        }
    }
    if (receiptPath != NULL) {
        (void)snprintf(receiptPath, receiptPathSz, "%s", path);
    }
    now = time(NULL);
    t = localtime(&now);
    if ((t != NULL) && (strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S", t) > 0U)) {
        /* 时间戳已生成 */
    } else {
        (void)snprintf(stamp, sizeof(stamp), "(n/a)");
    }

#define APPEND(...) do {                                                    \
        if (used < sizeof(text)) {                                          \
            n = snprintf(text + used, sizeof(text) - used, __VA_ARGS__);      \
            if (n > 0) { used += (size_t)n; }                                  \
            if (used > sizeof(text)) { used = sizeof(text); }                 \
        }                                                                   \
    } while (0)

    APPEND("==== 通用 Bootloader 生产烧录合并镜像回执 ====\n");
    APPEND("工具版本      : blpack 1.0.0 (merge)\n");
    APPEND("生成时间      : %s\n", stamp);
    APPEND("目标平台      : %s (%s)\n",
           (pi != NULL) ? pi->key : "?", (pi != NULL) ? pi->chip : "?");
    APPEND("烧录基址      : 0x%08lX\n",
           (unsigned long)((pi != NULL) ? pi->flashBase : 0UL));
    APPEND("镜像长度      : %lu 字节 (%s)\n", (unsigned long)res->imageSize,
           (opt->fullChip != 0) ? "整片 Flash" : "仅到 APP 区末，其余扇区须保持擦除态");
    APPEND("Node_ID       : %u   [Boot 注入区 / A 槽头 / B 槽头 / 表单 四处一致]\n",
           (unsigned)res->nodeId);
    APPEND("DevType       : %u\n", (unsigned)res->head.devType);
    APPEND("APP 版本      : %u.%u (两位版本号)\n",
           (unsigned)res->head.verMajor, (unsigned)res->head.verMinor);
    APPEND("HW_Ver / SN   : %u / 0x%08lX\n",
           (unsigned)res->head.hwVer, (unsigned long)res->head.sn);
    APPEND("输入 BOOT     : %s\n", (opt->bootPath != NULL) ? opt->bootPath : "(none)");
    APPEND("输入 APP      : %s (%s)\n",
           (opt->appPath != NULL) ? opt->appPath : "(none)",
           (res->fromPackage != 0) ? "已有升级包" : "裸 APP bin");
    APPEND("---- 地址布局（相对烧录基址的偏移 / 绝对地址）----\n");
    APPEND("  Bootloader  : 0x%08lX / 0x%08lX  长度 %lu B  CRC32=0x%08lX\n",
           (unsigned long)0U,
           (unsigned long)((pi != NULL) ? pi->flashBase : 0UL),
           (unsigned long)g->bootSize, (unsigned long)res->bootCrc32);
    APPEND("    nodeId cfg: 0x%08lX / 0x%08lX  8 B = 44 4E 4C 42 %02X FF FF FF\n",
           (unsigned long)g->cfgOffset,
           (unsigned long)((pi != NULL) ? pi->nodeCfgAddr : 0UL),
           (unsigned)res->nodeId);
    APPEND("  APP_INFO A  : 0x%08lX / 0x%08lX  36 B 有效头\n",
           (unsigned long)g->slotA,
           (unsigned long)((pi != NULL) ? (pi->flashBase + g->slotA) : 0UL));
    APPEND("  APP_INFO B  : 0x%08lX / 0x%08lX  36 B 有效头\n",
           (unsigned long)g->slotB,
           (unsigned long)((pi != NULL) ? (pi->flashBase + g->slotB) : 0UL));
    APPEND("  APP 区      : 0x%08lX / 0x%08lX  fwSize=%lu  fwCrc32=0x%08lX\n",
           (unsigned long)g->appOffset,
           (unsigned long)((pi != NULL) ? pi->loadAddr : 0UL),
           (unsigned long)res->fwSize, (unsigned long)res->fwCrc32);
    APPEND("  空洞区      : 全 0xFF（擦除态）\n");
    APPEND("---- 校验 ----\n");
    APPEND("  headCrc     : 0x%04X  [CRC-16/CCITT-FALSE, 覆盖 36 B 头]\n",
           (unsigned)res->headCrc);
    APPEND("  CRC 自检    : 0x0376E6E7 / 0x29B1  PASS\n");
    APPEND("  回读校验    : bp_merge_verify PASS（四处 nodeId / A=B 槽头 / APP CRC32 / 空洞区）\n");
    APPEND("---- 产物 ----\n");
    APPEND("  合并镜像    : %s\n", res->path);
    APPEND("提示          : 量产烧录器从烧录基址开始一次写入；勿与 Keil Download/axf 混用，\n");
    APPEND("                后者会抹掉 Boot 末尾 8 B nodeId 固化区。\n");
#undef APPEND

    return bp_file_write_atomic(path, (const uint8_t *)text, used, force, err, errsz);
}

bpStatus_t bp_merge(const bpMergeOpt_t *opt, bpMergeResult_t *res,
                    char *err, size_t errsz)
{
    const bpPlatformInfo_t *pi;
    bpGeom_t g;
    bpBuf_t boot = { NULL, 0U };
    bpMergeReport_t rep;
    bpMeta_t meta;
    uint8_t *fw = NULL;
    uint8_t *image = NULL;
    uint8_t head[BP_IMAGE_HEAD_SIZE];
    uint32_t fwSize, fwCrc, imageSize;
    int fromPkg;
    bpStatus_t st;

    if ((opt == NULL) || (res == NULL)) {
        bp_errf(err, errsz, "merge 参数为空");
        return BP_ERR_USAGE;
    }
    memset(res, 0, sizeof(*res));
    pi = bp_platform_info(opt->plat);
    if ((pi == NULL) || (opt->bootPath == NULL) ||
        (opt->appPath == NULL) || (opt->outPath == NULL)) {
        bp_errf(err, errsz, "merge 参数不合法（平台 / boot / app / out）");
        return BP_ERR_USAGE;
    }
    if ((opt->nodeId < BP_NODE_ID_MIN) || (opt->nodeId > BP_NODE_ID_MAX)) {
        bp_errf(err, errsz, "nodeId 不在 1~8 范围");
        return BP_ERR_META;
    }
    if (!bp_crc_self_test()) {
        bp_errf(err, errsz, "CRC 自检向量未通过，拒绝生成镜像");
        return BP_ERR_CRC;
    }
    bp_merge_geometry(opt->plat, &g);
    if ((g.appInfoSize < (2U * BP_IMAGE_HEAD_SIZE)) ||
        (g.imageMin > g.flashSize)) {
        bp_errf(err, errsz, "平台分区参数推导异常，无法生成合并镜像");
        return BP_ERR_META;
    }
    if (opt->metaGiven != 0) {
        meta = opt->meta;
        meta.nodeId = opt->nodeId;
        meta.flags  = (uint32_t)BP_FLAG_VALID;
        st = bp_meta_check(&meta, err, errsz);
        if (st != BP_OK) {
            return st;
        }
    } else {
        memset(&meta, 0, sizeof(meta));
    }

    st = bp_file_read(opt->bootPath, &boot, 0U, err, errsz);
    if (st != BP_OK) {
        return st;
    }
    if (boot.len != (size_t)g.bootSize) {
        bp_errf(err, errsz, "Bootloader bin 长度 %lu != %s 的 bootSize %lu",
                (unsigned long)boot.len, pi->key, (unsigned long)g.bootSize);
        bp_buf_free(&boot);
        return BP_ERR_INPUT;
    }
    st = merge_load_app(opt, &g, &meta, &fw, &fwSize, &fwCrc, &fromPkg, err, errsz);
    if (st != BP_OK) {
        bp_buf_free(&boot);
        return st;
    }

    imageSize = (opt->fullChip != 0) ? g.flashSize : g.imageMin;
    image = (uint8_t *)malloc((size_t)imageSize);
    if (image == NULL) {
        bp_buf_free(&boot);
        free(fw);
        bp_errf(err, errsz, "内存分配失败");
        return BP_ERR_INPUT;
    }
    memset(image, (int)BP_FW_PAD_BYTE, (size_t)imageSize);
    memcpy(image, boot.data, (size_t)g.bootSize);
    bp_buf_free(&boot);

    st = bp_boot_inject_buf(image, (size_t)g.bootSize, opt->plat,
                            opt->nodeId, err, errsz);
    if (st != BP_OK) {
        free(fw);
        free(image);
        return st;
    }

    bp_head_build(head, &meta, fwSize, fwCrc, pi->loadAddr);
    st = bp_head_check(head, opt->plat, err, errsz);
    if (st != BP_OK) {
        free(fw);
        free(image);
        return st;
    }
    memcpy(&image[g.slotA], head, sizeof(head));
    memcpy(&image[g.slotB], head, sizeof(head));
    memcpy(&image[g.appOffset], fw, (size_t)fwSize);
    free(fw);

    st = bp_file_write_atomic(opt->outPath, image, (size_t)imageSize,
                              opt->force, err, errsz);
    if (st != BP_OK) {
        free(image);
        return st;
    }
    free(image);

    /* 输出自检：回读逐项校验，失败即删除产物，不留下坏镜像 */
    st = bp_merge_verify(opt->outPath, opt->plat, opt->nodeId, &rep, err, errsz);
    if (st != BP_OK) {
        (void)remove(opt->outPath);
        return st;
    }

    (void)snprintf(res->path, sizeof(res->path), "%s", opt->outPath);
    res->imageSize   = imageSize;
    res->bootCrc32   = rep.bootCrc32;
    res->fwSize      = fwSize;
    res->fwCrc32     = fwCrc;
    res->headCrc     = rep.head.headCrc;
    res->nodeId      = opt->nodeId;
    bp_head_unpack(head, &res->head);
    res->fromPackage = fromPkg;
    res->geom        = g;

    st = merge_receipt_write(opt->outPath, opt, res, opt->force,
                             res->receipt, sizeof(res->receipt), err, errsz);
    if (st != BP_OK) {
        (void)remove(opt->outPath);
        return st;
    }
    return BP_OK;
}
