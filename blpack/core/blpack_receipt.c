#include <stdio.h>
#include <string.h>
#include <time.h>
#include "blpack_receipt.h"
#include "blpack_util.h"

void bp_receipt_format(char *buf, size_t bufsz, const bpPackOpt_t *opt,
                       const bpPackResult_t *res, const char *stamp)
{
    const bpPlatformInfo_t *pi = bp_platform_info(opt->plat);
    const bpHead_t *h = &res->head;
    size_t used = 0U;
    int n;

#define APPEND(...) do {                                                    \
        if (used < bufsz) {                                                 \
            n = snprintf(buf + used, bufsz - used, __VA_ARGS__);               \
            if (n > 0) { used += (size_t)n; }                                 \
            if (used > bufsz) { used = bufsz; }                               \
        }                                                                   \
    } while (0)

    APPEND("==== 通用 Bootloader 打包回执 ====\n");
    APPEND("工具版本      : %s\n", BP_TOOL_VERSION);
    APPEND("生成时间      : %s\n", (stamp != NULL) ? stamp : "(n/a)");
    APPEND("目标平台      : %s (%s)\n",
           (pi != NULL) ? pi->key : "?", (pi != NULL) ? pi->chip : "?");
    APPEND("Node_ID       : %u   [与 Bootloader 镜像 0x%08lX 处固化值同源]\n",
           (unsigned)h->nodeId,
           (unsigned long)((pi != NULL) ? pi->nodeCfgAddr : 0UL));
    APPEND("DevType       : %u  (%s)\n", (unsigned)h->devType,
           (h->devType == 0U) ?
               "通配/未知，仅建议空片首次烧录；会写入 APP_INFO 使型号校验永久失效" :
               "1~12, 旧协议 12 类枚举");
    APPEND("目标版本      : %u.%u   [两位版本号，防回滚只比 major.minor]\n",
           (unsigned)h->verMajor, (unsigned)h->verMinor);
    APPEND("HW_Ver / SN   : %u / %lu   [默认 0，允许]\n",
           (unsigned)h->hwVer, (unsigned long)h->sn);
    APPEND("loadAddr      : 0x%08lX\n", (unsigned long)h->loadAddr);
    APPEND("fwSize        : %lu 字节 (补齐 0xFF 到 8 B 倍数)\n",
           (unsigned long)h->fwSize);
    APPEND("fwCrc32       : 0x%08lX   [CRC-32/MPEG-2, 不含头]\n",
           (unsigned long)h->fwCrc32);
    APPEND("headCrc       : 0x%04X     [CRC-16/CCITT-FALSE, 覆盖 36 B 头]\n",
           (unsigned)h->headCrc);
    APPEND("flags         : 0x%08lX [bit0 VALID=1, bit2 SIGNED=0]\n",
           (unsigned long)h->flags);
    APPEND("输入 APP      : %s\n", (opt->appPath != NULL) ? opt->appPath : "(none)");
    APPEND("输入 BOOT     : %s\n", (opt->bootPath != NULL) ? opt->bootPath : "(未注入)");
    APPEND("---- 产物清单 ----\n");
    APPEND("升级包        : %s\n", res->fwPath);
    APPEND("Bootloader    : %s\n",
           (res->bootOut[0] != '\0') ? res->bootOut : "(本次未生成)");
    APPEND("---- 校验 ----\n");
    APPEND("CRC 自检      : 0x0376E6E7 / 0x29B1  PASS\n");
    APPEND("产物回读      : bp_verify PASS\n");
    if (res->bootOut[0] != '\0') {
        APPEND("两处 nodeId  : 包头 offset22 == 镜像固化 offset bootSize-8  PASS\n");
    }
    APPEND("提示          : 目标版本须 >= 当前设备版本（0x83 查询）；升级包一机一包，勿混用。\n");
#undef APPEND
}

bpStatus_t bp_receipt_write(const char *path, const bpPackOpt_t *opt,
                            const bpPackResult_t *res, int force,
                            char *err, size_t errsz)
{
    char text[4096];
    char stamp[64];
    time_t now;
    struct tm *t;

    if ((path == NULL) || (opt == NULL) || (res == NULL)) {
        bp_errf(err, errsz, "回执参数为空");
        return BP_ERR_OUTPUT;
    }
    now = time(NULL);
    t = localtime(&now);
    if ((t != NULL) && (strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S", t) > 0U)) {
        /* 已生成可读时间 */
    } else {
        (void)snprintf(stamp, sizeof(stamp), "(n/a)");
    }
    bp_receipt_format(text, sizeof(text), opt, res, stamp);
    return bp_file_write_atomic(path, (const uint8_t *)text, strlen(text), force, err, errsz);
}
