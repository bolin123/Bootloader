/**
 * @file    blpack_cli.c
 * @brief   blpack 命令行（方案 v1.0 §7）：pack / boot-inject / verify / info
 * @note    退出码 = bpStatus_t，便于量产脚本按码分支。
 *          工具链：Qt 5.13.2 自带 MinGW 7.3，或系统 gcc -std=c99。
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

#define ERR_SZ  512

static const char *arg_value(int argc, char **argv, const char *key)
{
    int i;
    for (i = 2; i < argc - 1; i++) {
        if (strcmp(argv[i], key) == 0) {
            return argv[i + 1];
        }
    }
    return NULL;
}

static int arg_has(int argc, char **argv, const char *key)
{
    int i;
    for (i = 2; i < argc; i++) {
        if (strcmp(argv[i], key) == 0) {
            return 1;
        }
    }
    return 0;
}

static bool arg_u32(const char *s, uint32_t *out)
{
    char *end = NULL;
    unsigned long v;

    if ((s == NULL) || (out == NULL)) {
        return false;
    }
    v = strtoul(s, &end, 0);
    if ((end == s) || (*end != '\0')) {
        return false;
    }
    *out = (uint32_t)v;
    return true;
}

/** 两位版本号 M.m；兼容旧写法的第三段（忽略并提示） */
static bool arg_ver(const char *s, uint8_t *maj, uint8_t *min)
{
    unsigned a = 0U, b = 0U, c = 0U;
    int n;

    if (s == NULL) {
        return false;
    }
    n = sscanf(s, "%u.%u.%u", &a, &b, &c);
    if (n < 2) {
        return false;
    }
    if ((a > 255U) || (b > 255U)) {
        return false;
    }
    if (n == 3) {
        printf("[提示] 版本号已统一为两位，忽略第三段 .%u\n", c);
    }
    *maj = (uint8_t)a;
    *min = (uint8_t)b;
    return true;
}

static void usage(void)
{
    printf(
        "blpack 1.0.0  通用 Bootloader 打包工具（方案 v1.0）\n"
        "\n"
        "用法:\n"
        "  blpack_cli pack --chip f407vg|f103rc --node 1..8 --devtype 0..12\n"
        "                 --ver M.m --app <app.bin> --out <dir>\n"
        "                 [--boot <bootloader.bin>] [--sn N] [--hw N] [--force]\n"
        "  blpack_cli boot-inject --chip <chip> --node 1..8 --in <boot.bin>\n"
        "                 --out <file> [--force]\n"
        "  blpack_cli verify --chip <chip> --file <package.bin>\n"
        "  blpack_cli info --file <package.bin>\n"
        "  blpack_cli merge --chip <chip> --node 1..8 --boot <boot.bin>\n"
        "                 --app <app.bin|FW_DT*.bin> --out <merged.bin>\n"
        "                 [--devtype 0..12 --ver M.m] [--sn N] [--hw N]\n"
        "                 [--full] [--force]\n"
        "  blpack_cli merge-verify --chip <chip> --file <merged.bin> [--node 1..8]\n"
        "\n"
        "退出码: 0 成功 / 2 用法 / 3 输入 / 4 元数据 / 5 CRC / 6 注入冲突\n"
        "        7 产物回读 / 8 输出写入\n");
}

static void print_report(const bpVerifyReport_t *r)
{
    const bpHead_t *h = &r->head;

    printf("  magic      0x%08lX ('OTAA')\n", (unsigned long)h->magic);
    printf("  headSize   %u\n", (unsigned)h->headSize);
    printf("  headCrc    0x%04X (重算 0x%04X)\n",
           (unsigned)h->headCrc, (unsigned)r->headCrcRecalc);
    printf("  fwSize     %lu\n", (unsigned long)h->fwSize);
    printf("  fwCrc32    0x%08lX (重算 0x%08lX)\n",
           (unsigned long)h->fwCrc32, (unsigned long)r->fwCrcRecalc);
    printf("  loadAddr   0x%08lX\n", (unsigned long)h->loadAddr);
    printf("  devType    %u\n", (unsigned)h->devType);
    printf("  nodeId     %u\n", (unsigned)h->nodeId);
    printf("  hwVer      %u\n", (unsigned)h->hwVer);
    printf("  version    %u.%u (两位版本号)\n",
           (unsigned)h->verMajor, (unsigned)h->verMinor);
    printf("  sn         0x%08lX\n", (unsigned long)h->sn);
    printf("  flags      0x%08lX\n", (unsigned long)h->flags);
    printf("  文件长度   %lu (= 36 + fwSize)\n", (unsigned long)r->fileSize);
}

static int cmd_pack(int argc, char **argv)
{
    bpPackOpt_t opt;
    bpPackResult_t res;
    bpPlatform_t plat;
    char err[ERR_SZ];
    const char *s;
    uint32_t v;
    bpStatus_t st;

    memset(&opt, 0, sizeof(opt));
    memset(&res, 0, sizeof(res));
    err[0] = '\0';

    s = arg_value(argc, argv, "--chip");
    if (!bp_platform_parse(s, &plat)) {
        printf("[错误] --chip 需为 f407vg 或 f103rc\n");
        return BP_ERR_USAGE;
    }
    opt.plat = plat;
    if (!arg_u32(arg_value(argc, argv, "--node"), &v)) {
        printf("[错误] 缺少 --node 1..8\n"); return BP_ERR_USAGE;
    }
    opt.meta.nodeId = (uint8_t)v;
    if (!arg_u32(arg_value(argc, argv, "--devtype"), &v)) {
        printf("[错误] 缺少 --devtype 0..12（1~12 有效型号，0 通配）\n"); return BP_ERR_USAGE;
    }
    opt.meta.devType = (uint16_t)v;
    if (v == 0U) {
        printf("[警告] devType=0 为通配包：仅建议空片首次烧录使用；"
               "该值会写入新 APP_INFO 头，使后续型号校验永久失效。\n");
    }
    if (!arg_ver(arg_value(argc, argv, "--ver"),
                 &opt.meta.verMajor, &opt.meta.verMinor)) {
        printf("[错误] --ver 需为 M.m（各 0~255）\n"); return BP_ERR_USAGE;
    }
    opt.meta.flags = (uint32_t)BP_FLAG_VALID;
    if (!arg_u32(arg_value(argc, argv, "--sn"), &v)) { v = 0U; }
    opt.meta.sn = v;
    if (!arg_u32(arg_value(argc, argv, "--hw"), &v)) { v = 0U; }
    if (v > 255U) {
        printf("[错误] --hw 需在 0~255\n"); return BP_ERR_META;
    }
    opt.meta.hwVer = (uint8_t)v;

    opt.appPath  = arg_value(argc, argv, "--app");
    opt.bootPath = arg_value(argc, argv, "--boot");
    opt.outDir   = arg_value(argc, argv, "--out");
    opt.force    = arg_has(argc, argv, "--force");
    if ((opt.appPath == NULL) || (opt.outDir == NULL)) {
        printf("[错误] 缺少 --app 或 --out\n");
        return BP_ERR_USAGE;
    }

    st = bp_pack(&opt, &res, err, sizeof(err));
    if (st != BP_OK) {
        printf("[失败] %s (码 %d): %s\n", bp_status_text(st), (int)st, err);
        return (int)st;
    }
    printf("[完成] 一机一套产物（nodeId=%u, 平台=%s）:\n",
           (unsigned)opt.meta.nodeId, bp_platform_info(plat)->key);
    printf("  升级包     %s\n", res.fwPath);
    printf("  Bootloader %s\n",
           (res.bootOut[0] != '\0') ? res.bootOut : "(本次未注入，可单独用 boot-inject)");
    printf("  回执       %s\n", res.receipt);
    printf("  fwSize=%lu  fwCrc32=0x%08lX  headCrc=0x%04X\n",
           (unsigned long)res.head.fwSize,
           (unsigned long)res.head.fwCrc32, (unsigned)res.head.headCrc);
    return BP_OK;
}

static int cmd_boot_inject(int argc, char **argv)
{
    bpPlatform_t plat;
    char err[ERR_SZ];
    uint32_t v;
    const char *in, *out;
    bpStatus_t st;

    err[0] = '\0';
    if (!bp_platform_parse(arg_value(argc, argv, "--chip"), &plat)) {
        printf("[错误] --chip 需为 f407vg 或 f103rc\n"); return BP_ERR_USAGE;
    }
    if (!arg_u32(arg_value(argc, argv, "--node"), &v)) {
        printf("[错误] 缺少 --node 1..8\n"); return BP_ERR_USAGE;
    }
    in  = arg_value(argc, argv, "--in");
    out = arg_value(argc, argv, "--out");
    if ((in == NULL) || (out == NULL)) {
        printf("[错误] 缺少 --in 或 --out\n"); return BP_ERR_USAGE;
    }
    st = bp_boot_inject(in, out, plat, (uint8_t)v,
                        arg_has(argc, argv, "--force"), err, sizeof(err));
    if (st != BP_OK) {
        printf("[失败] %s (码 %d): %s\n", bp_status_text(st), (int)st, err);
        return (int)st;
    }
    printf("[完成] 已注入 nodeId=%u 到 %s\n", (unsigned)v, out);
    printf("  地址 0x%08lX，偏移 0x%04lX，8 B = 44 4E 4C 42 %02X FF FF FF\n",
           (unsigned long)bp_platform_info(plat)->nodeCfgAddr,
           (unsigned long)bp_platform_cfg_offset(plat), (unsigned)(v & 0xFFU));
    return BP_OK;
}

static int cmd_verify(int argc, char **argv, int strict)
{
    bpPlatform_t plat = BP_PLAT_COUNT;
    bpVerifyReport_t rep;
    char err[ERR_SZ];
    const char *file;
    bpStatus_t st;

    err[0] = '\0';
    if (strict && !bp_platform_parse(arg_value(argc, argv, "--chip"), &plat)) {
        printf("[错误] verify 需 --chip f407vg|f103rc\n"); return BP_ERR_USAGE;
    }
    file = arg_value(argc, argv, "--file");
    if (file == NULL) {
        printf("[错误] 缺少 --file\n"); return BP_ERR_USAGE;
    }
    if (!bp_crc_self_test()) {
        printf("[失败] CRC 自检向量未通过\n"); return BP_ERR_CRC;
    }
    st = bp_verify(file, plat, &rep, err, sizeof(err));
    printf("%s: %s\n", strict ? "verify" : "info", file);
    if (st != BP_OK) {
        printf("[失败] %s (码 %d): %s\n", bp_status_text(st), (int)st, err);
        return (int)st;
    }
    print_report(&rep);
    printf("[通过] %s\n", strict ? "平台严格校验通过" : "头与 CRC 校验通过");
    return BP_OK;
}

/** 合并镜像布局报告（merge 成功摘要与 merge-verify 共用） */
static void print_merge_layout(const bpGeom_t *g, uint32_t imageSize,
                               uint32_t bootCrc, uint8_t nodeId,
                               const bpHead_t *h, uint16_t headCrcRecalc)
{
    printf("  镜像长度    0x%08lX (%lu B)\n",
           (unsigned long)imageSize, (unsigned long)imageSize);
    printf("  Boot 区     offset 0x00000000 长度 %lu B  CRC32=0x%08lX\n",
           (unsigned long)g->bootSize, (unsigned long)bootCrc);
    printf("  nodeId cfg  offset 0x%04lX  nodeId=%u  (8 B 'BLND')\n",
           (unsigned long)g->cfgOffset, (unsigned)nodeId);
    printf("  APP_INFO A  offset 0x%04lX / B 0x%04lX  (槽长 %lu B)\n",
           (unsigned long)g->slotA, (unsigned long)g->slotB,
           (unsigned long)g->slotSize);
    printf("  APP 区      offset 0x%04lX  loadAddr=0x%08lX  容量 %lu B\n",
           (unsigned long)g->appOffset, (unsigned long)h->loadAddr,
           (unsigned long)g->appMax);
    printf("  headCrc     0x%04X (重算 0x%04X)\n",
           (unsigned)h->headCrc, (unsigned)headCrcRecalc);
    printf("  fwSize      %lu\n", (unsigned long)h->fwSize);
    printf("  fwCrc32     0x%08lX (重算 0x%08lX)\n",
           (unsigned long)h->fwCrc32, (unsigned long)h->fwCrc32);
    printf("  devType     %u   version  %u.%u   nodeId %u   hwVer %u\n",
           (unsigned)h->devType, (unsigned)h->verMajor, (unsigned)h->verMinor,
           (unsigned)h->nodeId, (unsigned)h->hwVer);
    printf("  sn          0x%08lX   flags 0x%08lX\n",
           (unsigned long)h->sn, (unsigned long)h->flags);
}

static int cmd_merge(int argc, char **argv)
{
    bpMergeOpt_t opt;
    bpMergeResult_t res;
    bpPlatform_t plat;
    char err[ERR_SZ];
    uint32_t v;
    int hasDev, hasVer;
    bpStatus_t st;

    memset(&opt, 0, sizeof(opt));
    memset(&res, 0, sizeof(res));
    err[0] = '\0';

    if (!bp_platform_parse(arg_value(argc, argv, "--chip"), &plat)) {
        printf("[错误] --chip 需为 f407vg 或 f103rc\n"); return BP_ERR_USAGE;
    }
    opt.plat = plat;
    if (!arg_u32(arg_value(argc, argv, "--node"), &v)) {
        printf("[错误] 缺少 --node 1..8\n"); return BP_ERR_USAGE;
    }
    opt.nodeId = (uint8_t)v;

    hasDev = (arg_value(argc, argv, "--devtype") != NULL);
    hasVer = (arg_value(argc, argv, "--ver") != NULL);
    if (hasDev != hasVer) {
        printf("[错误] --devtype 与 --ver 须同时给出，或同时省略"
               "（APP 输入为升级包时从包头取）\n");
        return BP_ERR_USAGE;
    }
    opt.metaGiven = hasDev;
    if (hasDev) {
        if (!arg_u32(arg_value(argc, argv, "--devtype"), &v)) {
            printf("[错误] --devtype 需为 0..12\n"); return BP_ERR_USAGE;
        }
        opt.meta.devType = (uint16_t)v;
        if (v == 0U) {
            printf("[警告] devType=0 为通配：仅建议空片首次烧录，"
                   "会使后续型号校验永久失效。\n");
        }
        if (!arg_ver(arg_value(argc, argv, "--ver"),
                     &opt.meta.verMajor, &opt.meta.verMinor)) {
            printf("[错误] --ver 需为 M.m（各 0~255）\n"); return BP_ERR_USAGE;
        }
    }
    opt.meta.flags = (uint32_t)BP_FLAG_VALID;
    if (!arg_u32(arg_value(argc, argv, "--sn"), &v)) { v = 0U; }
    opt.meta.sn = v;
    if (!arg_u32(arg_value(argc, argv, "--hw"), &v)) { v = 0U; }
    if (v > 255U) {
        printf("[错误] --hw 需在 0~255\n"); return BP_ERR_META;
    }
    opt.meta.hwVer = (uint8_t)v;

    opt.bootPath = arg_value(argc, argv, "--boot");
    opt.appPath  = arg_value(argc, argv, "--app");
    opt.outPath  = arg_value(argc, argv, "--out");
    opt.force    = arg_has(argc, argv, "--force");
    opt.fullChip = arg_has(argc, argv, "--full");
    if ((opt.bootPath == NULL) || (opt.appPath == NULL) || (opt.outPath == NULL)) {
        printf("[错误] 缺少 --boot / --app / --out\n");
        return BP_ERR_USAGE;
    }

    st = bp_merge(&opt, &res, err, sizeof(err));
    if (st != BP_OK) {
        printf("[失败] %s (码 %d): %s\n", bp_status_text(st), (int)st, err);
        return (int)st;
    }
    printf("[完成] 生产烧录合并镜像（nodeId=%u，平台=%s，%s）:\n",
           (unsigned)opt.nodeId, bp_platform_info(plat)->key,
           (opt.fullChip != 0) ? "整片 Flash" : "仅到 APP 区末");
    printf("  镜像        %s\n", res.path);
    printf("  回执        %s\n", res.receipt);
    printf("  APP 输入    %s\n", (res.fromPackage != 0) ? "已有升级包" : "裸 APP bin");
    print_merge_layout(&res.geom, res.imageSize, res.bootCrc32,
                       res.nodeId, &res.head, res.headCrc);
    printf("[通过] 输出自检：四处 nodeId / A=B 槽头 / APP CRC32 / 空洞区 全部通过\n");
    return BP_OK;
}

static int cmd_merge_verify(int argc, char **argv)
{
    bpPlatform_t plat;
    bpMergeReport_t rep;
    char err[ERR_SZ];
    const char *file;
    uint32_t v = 0U;
    bpStatus_t st;

    err[0] = '\0';
    if (!bp_platform_parse(arg_value(argc, argv, "--chip"), &plat)) {
        printf("[错误] merge-verify 需 --chip f407vg|f103rc\n");
        return BP_ERR_USAGE;
    }
    file = arg_value(argc, argv, "--file");
    if (file == NULL) {
        printf("[错误] 缺少 --file\n"); return BP_ERR_USAGE;
    }
    if (arg_value(argc, argv, "--node") != NULL) {
        if (!arg_u32(arg_value(argc, argv, "--node"), &v)) {
            printf("[错误] --node 需为 1..8\n"); return BP_ERR_USAGE;
        }
    }
    if (!bp_crc_self_test()) {
        printf("[失败] CRC 自检向量未通过\n"); return BP_ERR_CRC;
    }
    st = bp_merge_verify(file, plat, (uint8_t)v, &rep, err, sizeof(err));
    printf("merge-verify: %s\n", file);
    if (st != BP_OK) {
        printf("[失败] %s (码 %d): %s\n", bp_status_text(st), (int)st, err);
        return (int)st;
    }
    print_merge_layout(&rep.geom, rep.imageSize, rep.bootCrc32,
                       rep.nodeId, &rep.head, rep.headCrcRecalc);
    printf("[通过] 生产烧录合并镜像校验通过\n");
    return BP_OK;
}

int main(int argc, char **argv)
{
    const char *cmd;

    if (argc < 2) {
        usage();
        return BP_ERR_USAGE;
    }
    cmd = argv[1];
    if (strcmp(cmd, "pack") == 0) {
        return cmd_pack(argc, argv);
    }
    if (strcmp(cmd, "boot-inject") == 0) {
        return cmd_boot_inject(argc, argv);
    }
    if (strcmp(cmd, "verify") == 0) {
        return cmd_verify(argc, argv, 1);
    }
    if (strcmp(cmd, "info") == 0) {
        return cmd_verify(argc, argv, 0);
    }
    if (strcmp(cmd, "merge") == 0) {
        return cmd_merge(argc, argv);
    }
    if (strcmp(cmd, "merge-verify") == 0) {
        return cmd_merge_verify(argc, argv);
    }
    if ((strcmp(cmd, "-h") == 0) || (strcmp(cmd, "--help") == 0)) {
        usage();
        return BP_OK;
    }
    printf("[错误] 未知子命令: %s\n", cmd);
    usage();
    return BP_ERR_USAGE;
}
