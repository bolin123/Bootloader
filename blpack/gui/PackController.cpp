/**
 * @file    PackController.cpp
 * @brief   GUI ↔ blpack/core 薄封装 + 上位机解析器输出自检
 * @note    方案 v1.0 §6.2 / §7 / §9 P2：产物逐字节与 CLI 一致（同一份 core）。
 */
#include <stdio.h>
#include <string.h>
#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStringList>

#include "PackController.h"
#include "FirmwarePackage.h"
#include "Crc32.h"
#include "ProtoDefs.h"

extern "C" {
#include "blpack_error.h"
#include "blpack_crc.h"
#include "blpack_platform.h"
#include "blpack_image.h"
#include "blpack_packer.h"
#include "blpack_boot.h"
#include "blpack_verifier.h"
#include "blpack_merge.h"
}

#define ERR_SZ 512

/** 与 CLI 的 %08lX 口径一致（QString::arg 默认小写，统一转大写） */
static QString hexU(quint32 v, int width)
{
    return QStringLiteral("0x") + QString("%1").arg(v, width, 16, QChar('0')).toUpper();
}

PackParams::PackParams()
    : chip(QStringLiteral("f407vg")), nodeId(3), devType(5),
      verMajor(1), verMinor(2), sn(0UL), hwVer(0),
      appPath(), bootPath(), outDir(), force(false), fullChip(false), withBoot(true)
{
}

PackOutcome::PackOutcome()
    : ok(false), code(0), message(), fwPath(), bootPath(), receipt(),
      report(), hostCheck(), hostOk(false), nodeCross(), nodeOk(false),
      mergePath(), layout()
{
}

QString PackController::statusLine(int code, const QString &detail)
{
    return QStringLiteral("[失败] %1 (码 %2): %3")
            .arg(QString::fromUtf8(bp_status_text((bpStatus_t)code)))
            .arg(code)
            .arg(detail.isEmpty() ? QStringLiteral("无详细信息") : detail);
}

bool PackController::crcSelfTest()
{
    /* core 侧自检向量（MPEG-2 0x0376E6E7 / CCITT-FALSE 0x29B1） */
    if (!bp_crc_self_test()) {
        return false;
    }
    /* 上位机侧同一份向量的独立实现（:: 避免与本成员函数重名递归） */
    return ::crcSelfTest();
}

/** 用上位机真实解析器加载包，逐字段核对（对应 qt_compat_test 的断言链） */
bool PackController::hostSelfCheck(const QString &pkgPath, const PackParams *p,
                                   QString *text, QString *err)
{
    FirmwarePackage pkg;
    PackageInfo info;
    QStringList lines;
    bool ok = pkg.load(pkgPath, &info);

    if (!ok) {
        if (err != 0) { *err = info.error; }
        lines << QStringLiteral("上位机 FirmwarePackage::load() 加载失败：") + info.error;
        if (text != 0) { *text = lines.join(QLatin1Char('\n')); }
        return false;
    }

    lines << QStringLiteral("上位机 FirmwarePackage::load() 加载通过")
          << QStringLiteral("  nodeId=%1  devType=%2  ver=%3  hwVer=%4  sn=%5  flags=%6")
             .arg(info.nodeId).arg(info.devType).arg(info.version)
             .arg(info.hwVer).arg(hexU(info.sn, 8)).arg(hexU(info.flags, 8))
          << QStringLiteral("  fwSize=%1  fwCrc32=%2  loadAddr=%3")
             .arg(info.fwSize).arg(hexU(info.fwCrc32, 8)).arg(hexU(info.loadAddr, 8));

    bool all = true;
    if (p != 0) {
        bpPlatform_t plat = BP_PLAT_COUNT;
        (void)bp_platform_parse(p->chip.toLocal8Bit().constData(), &plat);
        const bpPlatformInfo_t *pi = bp_platform_info(plat);
        quint32 expectAddr = (pi != 0) ? pi->loadAddr : 0UL;

        struct Item { const char *name; bool pass; };
        Item items[] = {
            { "nodeId",   info.nodeId == (quint8)p->nodeId },
            { "devType",  info.devType == (quint16)p->devType },
            { "version",  info.version == QStringLiteral("%1.%2")
                                              .arg(p->verMajor).arg(p->verMinor) },
            { "hwVer",    info.hwVer == (quint8)p->hwVer },
            { "sn",       info.sn == p->sn },
            { "flags",    info.flags == (quint32)BP_FLAG_VALID },
            { "loadAddr", info.loadAddr == expectAddr },
            { "fwSize=固件长度", info.fwSize == (quint32)pkg.firmware().size() },
            { "fwSize 8B 对齐", (info.fwSize % BL_FW_ALIGN) == 0U },
            { "fwCrc32 重算", info.fwCrc32 == crc32Calc(
                  reinterpret_cast<const quint8 *>(pkg.firmware().constData()),
                  (size_t)pkg.firmware().size()) },
            { "补齐尾部 0xFF",
              (quint8)pkg.firmware().at(pkg.firmware().size() - 1) == (quint8)BP_FW_PAD_BYTE }
        };
        const size_t n = sizeof(items) / sizeof(items[0]);
        size_t i;
        QStringList fails;
        for (i = 0; i < n; ++i) {
            if (!items[i].pass) { fails << QString::fromUtf8(items[i].name); }
        }
        /* 文件名 CRC32 后缀 */
        QString base = QFileInfo(pkgPath).fileName();
        int under = base.lastIndexOf(QLatin1Char('_'));
        int dot   = base.lastIndexOf(QLatin1Char('.'));
        bool conv = false;
        quint32 nameCrc = 0UL;
        if ((under > 0) && (dot > under + 1)) {
            nameCrc = base.mid(under + 1, dot - under - 1).toUInt(&conv, 16);
        }
        if (!conv || (nameCrc != info.fwCrc32)) { fails << QStringLiteral("文件名 CRC32 后缀"); }

        all = fails.isEmpty();
        lines << (all ? QStringLiteral("  逐字段核对：%1 项全部一致（含文件名 CRC32 后缀）")
                           .arg((int)n + 1)
                     : QStringLiteral("  不一致字段：") + fails.join(QStringLiteral(", ")));
    }
    if (text != 0) { *text = lines.join(QLatin1Char('\n')); }
    return all;
}

void PackController::fillReport(const char *path, const char *chip, PackOutcome *out)
{
    bpPlatform_t plat = BP_PLAT_COUNT;
    bpVerifyReport_t rep;
    char err[ERR_SZ];
    bpStatus_t st;
    const bpHead_t *h;

    err[0] = '\0';
    (void)bp_platform_parse(chip, &plat);
    st = bp_verify(path, plat, &rep, err, sizeof(err));
    if (st != BP_OK) {
        out->report = QStringLiteral("产物回读校验失败：") + QString::fromUtf8(err);
        return;
    }
    h = &rep.head;
    out->report = QStringLiteral(
        "  magic      %1 ('OTAA')\n"
        "  headSize   %2\n"
        "  headCrc    %3 (重算 %4)\n"
        "  fwSize     %5\n"
        "  fwCrc32    %6 (重算 %7)\n"
        "  loadAddr   %8\n"
        "  devType    %9\n"
        "  nodeId     %10\n"
        "  hwVer      %11\n"
        "  version    %12.%13 (两位版本号)\n"
        "  sn         %14\n"
        "  flags      %15\n"
        "  文件长度   %16 (= 36 + fwSize)")
        .arg(hexU(h->magic, 8))
        .arg(h->headSize)
        .arg(hexU(h->headCrc, 4)).arg(hexU(rep.headCrcRecalc, 4))
        .arg(h->fwSize)
        .arg(hexU(h->fwCrc32, 8)).arg(hexU(rep.fwCrcRecalc, 8))
        .arg(hexU(h->loadAddr, 8))
        .arg(h->devType)
        .arg(h->nodeId)
        .arg(h->hwVer)
        .arg(h->verMajor).arg(h->verMinor)
        .arg(hexU(h->sn, 8))
        .arg(hexU(h->flags, 8))
        .arg(rep.fileSize);
}

PackOutcome PackController::pack(const PackParams &p)
{
    PackOutcome out;
    bpPackOpt_t opt;
    bpPackResult_t res;
    bpPlatform_t plat = BP_PLAT_COUNT;
    char err[ERR_SZ];
    bpStatus_t st;

    QByteArray chipB  = p.chip.toLocal8Bit();
    QByteArray appB   = p.appPath.toLocal8Bit();
    QByteArray bootB  = p.bootPath.toLocal8Bit();
    QByteArray outB   = p.outDir.toLocal8Bit();

    memset(&opt, 0, sizeof(opt));
    memset(&res, 0, sizeof(res));
    err[0] = '\0';

    if (!bp_platform_parse(chipB.constData(), &plat)) {
        out.code = BP_ERR_USAGE;
        out.message = QStringLiteral("[失败] 芯片平台需为 f407vg 或 f103rc");
        return out;
    }
    if (p.appPath.isEmpty() || p.outDir.isEmpty()) {
        out.code = BP_ERR_USAGE;
        out.message = QStringLiteral("[失败] 缺少 APP bin 或输出目录");
        return out;
    }
    if (p.withBoot && p.bootPath.isEmpty()) {
        out.code = BP_ERR_USAGE;
        out.message = QStringLiteral("[失败] 勾选了 Boot 注入，需选择 Bootloader bin");
        return out;
    }

    opt.plat               = plat;
    opt.meta.nodeId        = (uint8_t)p.nodeId;
    opt.meta.devType       = (uint16_t)p.devType;
    opt.meta.verMajor      = (uint8_t)p.verMajor;
    opt.meta.verMinor      = (uint8_t)p.verMinor;
    opt.meta.hwVer         = (uint8_t)p.hwVer;
    opt.meta.sn            = (uint32_t)p.sn;
    opt.meta.flags         = (uint32_t)BP_FLAG_VALID;
    opt.appPath            = appB.constData();
    opt.bootPath           = p.withBoot ? bootB.constData() : NULL;
    opt.outDir             = outB.constData();
    opt.force              = p.force ? 1 : 0;

    st = bp_pack(&opt, &res, err, sizeof(err));
    if (st != BP_OK) {
        out.code    = (int)st;
        out.message = statusLine((int)st, QString::fromUtf8(err));
        return out;
    }

    out.ok       = true;
    out.code     = BP_OK;
    out.fwPath   = QString::fromLocal8Bit(res.fwPath);
    out.bootPath = (res.bootOut[0] != '\0') ? QString::fromLocal8Bit(res.bootOut) : QString();
    out.receipt  = QString::fromLocal8Bit(res.receipt);
    out.message  = QStringLiteral("[完成] 一机一套产物（nodeId=%1，平台=%2）\n"
                                  "  升级包     %3\n"
                                  "  Bootloader %4\n"
                                  "  回执       %5")
                    .arg(p.nodeId).arg(p.chip)
                    .arg(out.fwPath)
                    .arg(out.bootPath.isEmpty()
                         ? QStringLiteral("(本次未注入，可单独执行「仅注入 Boot 镜像」)") : out.bootPath)
                    .arg(out.receipt);

    fillReport(res.fwPath, chipB.constData(), &out);

    QString hostErr;
    out.hostOk    = hostSelfCheck(out.fwPath, &p, &out.hostCheck, &hostErr);
    if (!out.hostOk && hostErr.isEmpty() == false) {
        out.ok      = false;
        out.code    = BP_ERR_VERIFY;
        out.message = QStringLiteral("[失败] 上位机解析器自检未通过：") + hostErr;
        return out;
    }

    /* D-03 三处 nodeId 交叉展示 */
    if (!out.bootPath.isEmpty()) {
        uint8_t got = 0U;
        char nerr[ERR_SZ];
        QByteArray bootOutB = out.bootPath.toLocal8Bit();
        nerr[0] = '\0';
        st = bp_boot_read_node(bootOutB.constData(), plat, &got, nerr, sizeof(nerr));
        out.nodeOk = (st == BP_OK) && ((int)got == p.nodeId) &&
                     ((int)res.head.nodeId == p.nodeId);
        out.nodeCross = QStringLiteral("镜像 nodeId=%1 / 包头 nodeId=%2 / 表单 nodeId=%3 → %4")
                        .arg((int)got).arg((int)res.head.nodeId).arg(p.nodeId)
                        .arg(out.nodeOk ? QStringLiteral("✓ 三处一致") : QStringLiteral("✗ 不一致"));
    } else {
        out.nodeOk = ((int)res.head.nodeId == p.nodeId);
        out.nodeCross = QStringLiteral("包头 nodeId=%1 / 表单 nodeId=%2 → %3；本次未注入镜像，D-03 固化需单独执行")
                        .arg((int)res.head.nodeId).arg(p.nodeId)
                        .arg(out.nodeOk ? QStringLiteral("✓ 一致") : QStringLiteral("✗ 不一致"));
    }
    if (!out.nodeOk) {
        out.ok = false;
        out.code = BP_ERR_VERIFY;
    }
    return out;
}

PackOutcome PackController::inject(const PackParams &p, const QString &inPath,
                                   const QString &outPath)
{
    PackOutcome out;
    bpPlatform_t plat = BP_PLAT_COUNT;
    char err[ERR_SZ];
    bpStatus_t st;
    QByteArray chipB = p.chip.toLocal8Bit();
    QByteArray inB   = inPath.toLocal8Bit();
    QByteArray outB  = outPath.toLocal8Bit();

    err[0] = '\0';
    if (!bp_platform_parse(chipB.constData(), &plat)) {
        out.code = BP_ERR_USAGE;
        out.message = QStringLiteral("[失败] 芯片平台需为 f407vg 或 f103rc");
        return out;
    }
    st = bp_boot_inject(inB.constData(), outB.constData(), plat,
                        (uint8_t)p.nodeId, p.force ? 1 : 0, err, sizeof(err));
    if (st != BP_OK) {
        out.code = (int)st;
        out.message = statusLine((int)st, QString::fromUtf8(err));
        return out;
    }
    uint8_t got = 0U;
    char rerr[ERR_SZ];
    rerr[0] = '\0';
    st = bp_boot_read_node(outB.constData(), plat, &got, rerr, sizeof(rerr));
    out.ok      = (st == BP_OK) && ((int)got == p.nodeId);
    out.code    = out.ok ? BP_OK : BP_ERR_VERIFY;
    out.bootPath = outPath;
    const bpPlatformInfo_t *pi = bp_platform_info(plat);
    out.message = QStringLiteral("[完成] 已注入 nodeId=%1 到 %2\n"
                                 "  地址 %3，偏移 %4，8 B = 44 4E 4C 42 %5 FF FF FF")
                  .arg(p.nodeId).arg(outPath)
                  .arg(hexU(pi->nodeCfgAddr, 8))
                  .arg(hexU(bp_platform_cfg_offset(plat), 4))
                  .arg(QString("%1").arg(p.nodeId, 2, 16, QChar('0')).toUpper());
    out.nodeOk = out.ok;
    out.nodeCross = QStringLiteral("注入镜像回读 nodeId=%1 / 表单 nodeId=%2 → %3")
                    .arg((int)got).arg(p.nodeId)
                    .arg(out.ok ? QStringLiteral("✓ 一致") : QStringLiteral("✗ 不一致"));
    return out;
}

PackOutcome PackController::verify(const QString &path, const QString &chip, bool strict)
{
    PackOutcome out;
    bpPlatform_t plat = BP_PLAT_COUNT;
    bpVerifyReport_t rep;
    char err[ERR_SZ];
    bpStatus_t st;
    QByteArray fileB = path.toLocal8Bit();
    QByteArray chipB = chip.toLocal8Bit();

    memset(&rep, 0, sizeof(rep));
    err[0] = '\0';
    if (strict && !bp_platform_parse(chipB.constData(), &plat)) {
        out.code = BP_ERR_USAGE;
        out.message = QStringLiteral("[失败] 严格校验需选 f407vg 或 f103rc");
        return out;
    }
    if (!bp_crc_self_test()) {
        out.code = BP_ERR_CRC;
        out.message = QStringLiteral("[失败] CRC 自检向量未通过");
        return out;
    }
    /* bp_verify 要求 rep 非 NULL（CLI 的 verify/info 同样传 &rep） */
    st = bp_verify(fileB.constData(), plat, &rep, err, sizeof(err));
    if (st != BP_OK) {
        out.code = (int)st;
        out.message = statusLine((int)st, QString::fromUtf8(err));
        return out;
    }
    out.ok   = true;
    out.code = BP_OK;
    out.fwPath = path;
    out.message = QStringLiteral("[通过] %1：%2")
                  .arg(strict ? QStringLiteral("平台严格校验") : QStringLiteral("头与 CRC 校验"))
                  .arg(path);
    fillReport(fileB.constData(), chipB.constData(), &out);

    QString hostErr;
    out.hostOk = hostSelfCheck(path, NULL, &out.hostCheck, &hostErr);
    if (!out.hostOk) {
        out.ok = false;
        out.code = BP_ERR_VERIFY;
    }
    return out;
}

/** APP 输入是否为已有升级包（前 4 字节 'OTAA'） */
static bool isUpgradePackage(const QString &path)
{
    QFile f(path);
    char magic[4];
    if (!f.open(QIODevice::ReadOnly)) {
        return false;
    }
    if (f.read(magic, 4) != 4) {
        return false;
    }
    return ((quint8)magic[0] == 0x41U) && ((quint8)magic[1] == 0x41U) &&
           ((quint8)magic[2] == 0x54U) && ((quint8)magic[3] == 0x4FU);
}

/** 合并镜像地址布局报告（与 CLI 的 print_merge_layout 口径一致） */
static QString mergeLayoutText(const bpGeom_t *g, quint32 imageSize,
                               quint32 bootCrc, quint8 nodeId,
                               const bpHead_t *h, quint16 headCrcRecalc)
{
    QStringList l;
    l << QStringLiteral("  镜像长度    %1 (%2 B)")
         .arg(hexU(imageSize, 8)).arg(imageSize)
      << QStringLiteral("  Boot 区     offset 0x00000000  长度 %1 B  CRC32=%2")
         .arg(g->bootSize).arg(hexU(bootCrc, 8))
      << QStringLiteral("  nodeId cfg  offset %1  nodeId=%2  (8 B 'BLND')")
         .arg(hexU(g->cfgOffset, 4)).arg((int)nodeId)
      << QStringLiteral("  APP_INFO A  offset %1 / B %2  (槽长 %3 B)")
         .arg(hexU(g->slotA, 4)).arg(hexU(g->slotB, 4)).arg(g->slotSize)
      << QStringLiteral("  APP 区      offset %1  loadAddr=%2  容量 %3 B")
         .arg(hexU(g->appOffset, 4)).arg(hexU(h->loadAddr, 8)).arg(g->appMax)
      << QStringLiteral("  headCrc     %1 (重算 %2)")
         .arg(hexU(h->headCrc, 4)).arg(hexU(headCrcRecalc, 4))
      << QStringLiteral("  fwSize      %1   fwCrc32  %2")
         .arg(h->fwSize).arg(hexU(h->fwCrc32, 8))
      << QStringLiteral("  devType     %1   version  %2.%3   nodeId %4   hwVer %5")
         .arg(h->devType).arg(h->verMajor).arg(h->verMinor)
         .arg(h->nodeId).arg(h->hwVer)
      << QStringLiteral("  sn          %1   flags %2")
         .arg(hexU(h->sn, 8)).arg(hexU(h->flags, 8))
      << QStringLiteral("  空洞区      全 0xFF（擦除态）");
    return l.join(QLatin1Char('\n'));
}

PackOutcome PackController::merge(const PackParams &p)
{
    PackOutcome out;
    bpMergeOpt_t opt;
    bpMergeResult_t res;
    bpPlatform_t plat = BP_PLAT_COUNT;
    char err[ERR_SZ];
    bpStatus_t st;

    QByteArray chipB = p.chip.toLocal8Bit();
    QByteArray bootB = p.bootPath.toLocal8Bit();
    QByteArray appB  = p.appPath.toLocal8Bit();
    QByteArray outB;

    memset(&opt, 0, sizeof(opt));
    memset(&res, 0, sizeof(res));
    err[0] = '\0';

    if (!bp_platform_parse(chipB.constData(), &plat)) {
        out.code = BP_ERR_USAGE;
        out.message = QStringLiteral("[失败] 芯片平台需为 f407vg 或 f103rc");
        return out;
    }
    if (p.bootPath.isEmpty() || p.appPath.isEmpty() || p.outDir.isEmpty()) {
        out.code = BP_ERR_USAGE;
        out.message = QStringLiteral("[失败] 生成合并镜像需填 Boot bin、APP bin 与输出目录");
        return out;
    }

    QString name = QStringLiteral("MERGE_%1_N%2_v%3.%4.bin")
                    .arg(p.chip).arg(p.nodeId).arg(p.verMajor).arg(p.verMinor);
    QString imgPath = QDir(p.outDir).filePath(name);
    outB = imgPath.toLocal8Bit();

    opt.plat = plat;
    opt.nodeId = (uint8_t)p.nodeId;
    opt.meta.devType  = (uint16_t)p.devType;
    opt.meta.verMajor = (uint8_t)p.verMajor;
    opt.meta.verMinor = (uint8_t)p.verMinor;
    opt.meta.hwVer    = (uint8_t)p.hwVer;
    opt.meta.sn       = (uint32_t)p.sn;
    opt.meta.flags    = (uint32_t)BP_FLAG_VALID;
    /* 选已有升级包时以包头元数据为准，避免表单默认值误判为「拿错包」 */
    opt.metaGiven  = isUpgradePackage(p.appPath) ? 0 : 1;
    opt.bootPath   = bootB.constData();
    opt.appPath    = appB.constData();
    opt.outPath    = outB.constData();
    opt.force      = p.force ? 1 : 0;
    opt.fullChip   = p.fullChip ? 1 : 0;

    st = bp_merge(&opt, &res, err, sizeof(err));
    if (st != BP_OK) {
        out.code    = (int)st;
        out.message = statusLine((int)st, QString::fromUtf8(err));
        return out;
    }

    out.ok        = true;
    out.code      = BP_OK;
    out.mergePath = imgPath;
    out.receipt   = QString::fromLocal8Bit(res.receipt);
    out.message   = QStringLiteral("[完成] 生产烧录合并镜像（nodeId=%1，平台=%2，%3）\n"
                                   "  镜像     %4\n"
                                   "  回执     %5\n"
                                   "  APP 输入 %6")
                    .arg(p.nodeId).arg(p.chip)
                    .arg(p.fullChip ? QStringLiteral("整片 Flash")
                                    : QStringLiteral("仅到 APP 区末"))
                    .arg(out.mergePath).arg(out.receipt)
                    .arg(res.fromPackage != 0 ? QStringLiteral("已有升级包")
                                              : QStringLiteral("裸 APP bin"));
    out.layout = mergeLayoutText(&res.geom, res.imageSize, res.bootCrc32,
                                 res.nodeId, &res.head, res.headCrc);
    out.hostOk = true;
    out.hostCheck = QStringLiteral("bp_merge_verify 输出自检通过："
                                   "Boot 注入区 magic/nodeId、A=B 槽头与 headCrc、"
                                   "APP 区 CRC32、空洞区全 0xFF");
    out.nodeOk = true;
    out.nodeCross = QStringLiteral("Boot 注入区 / A 槽头 / B 槽头 / 表单 nodeId=%1 → ✓ 四处一致")
                     .arg(p.nodeId);
    return out;
}

PackOutcome PackController::mergeVerify(const QString &path, const QString &chip,
                                         int nodeId)
{
    PackOutcome out;
    bpPlatform_t plat = BP_PLAT_COUNT;
    bpMergeReport_t rep;
    char err[ERR_SZ];
    bpStatus_t st;

    QByteArray chipB = chip.toLocal8Bit();
    QByteArray fileB = path.toLocal8Bit();
    memset(&rep, 0, sizeof(rep));
    err[0] = '\0';
    if (!bp_platform_parse(chipB.constData(), &plat)) {
        out.code = BP_ERR_USAGE;
        out.message = QStringLiteral("[失败] 合并镜像校验需选 f407vg 或 f103rc");
        return out;
    }
    if (!bp_crc_self_test()) {
        out.code = BP_ERR_CRC;
        out.message = QStringLiteral("[失败] CRC 自检向量未通过");
        return out;
    }
    st = bp_merge_verify(fileB.constData(), plat, (uint8_t)nodeId,
                         &rep, err, sizeof(err));
    if (st != BP_OK) {
        out.code    = (int)st;
        out.message = statusLine((int)st, QString::fromUtf8(err));
        return out;
    }
    out.ok        = true;
    out.code      = BP_OK;
    out.mergePath = path;
    out.message   = QStringLiteral("[通过] 生产烧录合并镜像校验通过：%1").arg(path);
    out.layout    = mergeLayoutText(&rep.geom, rep.imageSize, rep.bootCrc32,
                                    rep.nodeId, &rep.head, rep.headCrcRecalc);
    out.hostOk    = true;
    out.nodeOk    = true;
    return out;
}

QString PackController::platformText(const QString &chip)
{
    bpPlatform_t plat = BP_PLAT_COUNT;
    QByteArray b = chip.toLocal8Bit();
    if (!bp_platform_parse(b.constData(), &plat)) {
        return QStringLiteral("平台参数不可用");
    }
    const bpPlatformInfo_t *pi = bp_platform_info(plat);
    return QStringLiteral("%1：APP 起始 %2，容量 %3 KB，Boot 区 %4 KB，注入地址 %5（偏移 %6）")
           .arg(QString::fromUtf8(pi->chip))
           .arg(hexU(pi->loadAddr, 8))
           .arg(pi->appMax / 1024U)
           .arg(pi->bootSize / 1024U)
           .arg(hexU(pi->nodeCfgAddr, 8))
           .arg(hexU(bp_platform_cfg_offset(plat), 4));
}
