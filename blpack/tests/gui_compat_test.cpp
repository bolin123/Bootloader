/**
 * @file    gui_compat_test.cpp
 * @brief   P2 验收（方案 §9 P2）：
 *          1) GUI 同一份内核 PackController 打包；
 *          2) 用上位机真实 FirmwarePackage::load() 逐字段加载验证；
 *          3) 与 CLI pack 产物（升级包 / Boot 镜像）逐字节比对；
 *          4) verify / info / boot-inject / 错误路径 / 不产半成品回归。
 * 用法：gui_compat_test <app.bin> <boot.bin> <guiOutDir> <cliOutDir> <emptyDir>
 */
#include <QCoreApplication>
#include <QString>
#include <QStringList>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QByteArray>
#include <stdio.h>

#include "PackController.h"
#include "FirmwarePackage.h"
#include "Crc32.h"
#include "ProtoDefs.h"

static int s_pass = 0;
static int s_fail = 0;

#define CHK(name, cond) do {                                                    \
        if (cond) { s_pass++; }                                                  \
        else { s_fail++; printf("FAIL: %s (line %d)\n", (name), __LINE__); }      \
    } while (0)

static QByteArray readAll(const QString &p)
{
    QFile f(p);
    if (!f.open(QIODevice::ReadOnly)) { return QByteArray(); }
    return f.readAll();
}

static QStringList dirFiles(const QString &dir)
{
    QStringList l = QDir(dir).entryList(QDir::Files, QDir::Name);
    l.sort();
    return l;
}

/** 独立地再用一次上位机解析器（不经 PackController 的 hostSelfCheck） */
static void hostLoadCheck(const QString &path, quint8 node, quint32 loadAddr)
{
    FirmwarePackage pkg;
    PackageInfo info;
    bool ok = pkg.load(path, &info);
    CHK("FirmwarePackage::load(GUI 产物)", ok);
    if (!ok) { printf("   error=%s\n", qPrintable(info.error)); return; }
    CHK("nodeId", info.nodeId == node);
    CHK("devType", info.devType == 5U);
    CHK("version 1.2 (two fields)", info.version == QStringLiteral("1.2"));
    CHK("hwVer 2", info.hwVer == 2U);
    CHK("sn 0x1234", info.sn == 0x1234UL);
    CHK("flags VALID", info.flags == 0x00000001UL);
    CHK("loadAddr", info.loadAddr == loadAddr);
    CHK("fwSize == firmware().size()", info.fwSize == (quint32)pkg.firmware().size());
    CHK("fwSize 8B aligned", (info.fwSize % BL_FW_ALIGN) == 0U);
    CHK("fwCrc32 recalc", info.fwCrc32 == crc32Calc(
            reinterpret_cast<const quint8 *>(pkg.firmware().constData()),
            (size_t)pkg.firmware().size()));
    CHK("padding 0xFF", (quint8)pkg.firmware().at(pkg.firmware().size() - 1) == 0xFFU);
    QString base = QFileInfo(path).fileName();
    int under = base.lastIndexOf('_');
    int dot = base.lastIndexOf('.');
    bool conv = false;
    quint32 nameCrc = base.mid(under + 1, dot - under - 1).toUInt(&conv, 16);
    CHK("filename CRC32 == head", conv && (nameCrc == info.fwCrc32));
}

/** 回执除「时间 / 输入路径 / 产物路径」行外应完全一致 */
static QString receiptCanonical(const QString &path)
{
    QString text = QString::fromUtf8(readAll(path));
    QStringList keep;
    const QString prefixes[] = {
        QStringLiteral("生成时间"), QStringLiteral("输入 APP"),
        QStringLiteral("输入 BOOT"), QStringLiteral("升级包"),
        QStringLiteral("Bootloader")
    };
    foreach (const QString &line, text.split(QLatin1Char('\n'))) {
        bool skip = false;
        for (int i = 0; i < 5; ++i) {
            if (line.trimmed().startsWith(prefixes[i])) { skip = true; break; }
        }
        if (!skip) { keep << line; }
    }
    return keep.join(QLatin1Char('\n'));
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (argc < 6) {
        printf("usage: gui_compat_test <app.bin> <boot.bin> <guiOutDir> <cliOutDir> <emptyDir>\n");
        return 2;
    }
    const QString appBin  = QString::fromLocal8Bit(argv[1]);
    const QString bootBin = QString::fromLocal8Bit(argv[2]);
    const QString guiOut   = QString::fromLocal8Bit(argv[3]);
    const QString cliOut   = QString::fromLocal8Bit(argv[4]);
    const QString emptyDir = QString::fromLocal8Bit(argv[5]);

    CHK("CRC 双份自检", PackController::crcSelfTest());

    PackParams p;
    p.chip = QStringLiteral("f407vg");
    p.nodeId = 3;
    p.devType = 5;
    p.verMajor = 1; p.verMinor = 2;
    p.sn = 0x1234UL;
    p.hwVer = 2;
    p.appPath = appBin;
    p.bootPath = bootBin;
    p.outDir = guiOut;
    p.force = true;
    p.withBoot = true;

    /* ---- 1. GUI 内核打包 ---- */
    PackOutcome out = PackController::pack(p);
    printf("--- GUI pack ---\n%s\n", qPrintable(out.message));
    CHK("pack ok", out.ok);
    CHK("pack code 0", out.code == 0);
    CHK("fwPath 非空", !out.fwPath.isEmpty());
    CHK("bootPath 非空", !out.bootPath.isEmpty());
    CHK("receipt 非空", !out.receipt.isEmpty());
    CHK("上位机解析自检通过", out.hostOk);
    CHK("nodeId 三处一致", out.nodeOk);
    CHK("report 含 nodeId", out.report.contains(QStringLiteral("nodeId     3")));
    CHK("report 含 loadAddr", out.report.contains(QStringLiteral("0x08020000")));
    CHK("report 含 version", out.report.contains(QStringLiteral("1.2 (两位版本号)")));
    CHK("hostCheck 逐字段一致", out.hostCheck.contains(QStringLiteral("项全部一致")));
    CHK("nodeCross 三处一致", out.nodeCross.contains(QStringLiteral("✓ 三处一致")));
    CHK("platformText 注入地址",
        PackController::platformText(QStringLiteral("f407vg")).contains(QStringLiteral("0x08007FF8")));
    CHK("platformText F103 注入地址",
        PackController::platformText(QStringLiteral("f103rc")).contains(QStringLiteral("0x08007FF8")));

    if (!out.ok) { printf("\ngui_compat_test: %d PASS, %d FAIL\n", s_pass, s_fail); return 1; }

    /* ---- 2. 上位机加载验证（独立再跑一次 FirmwarePackage::load） ---- */
    hostLoadCheck(out.fwPath, 3U, BL_APP_START_F407);
    printf("--- 上位机解析自检 ---\n%s\n", qPrintable(out.hostCheck));

    /* ---- 3. 与 CLI 产物逐字节比对 ---- */
    QStringList gf = dirFiles(guiOut);
    QStringList cf = dirFiles(cliOut);
    printf("--- GUI 产物: %s\n--- CLI 产物: %s\n",
           qPrintable(gf.join(QStringLiteral(", "))),
           qPrintable(cf.join(QStringLiteral(", "))));
    CHK("产物清单一致（三件套）", gf == cf);
    CHK("清单 3 个文件", (gf.size() == 3));

    QString gFw  = guiOut + QStringLiteral("/") + gf.filter(QStringLiteral("FW_")).value(0);
    QString cFw  = cliOut + QStringLiteral("/") + cf.filter(QStringLiteral("FW_")).value(0);
    QString gBl  = guiOut + QStringLiteral("/") + gf.filter(QStringLiteral("BL_")).value(0);
    QString cBl  = cliOut + QStringLiteral("/") + cf.filter(QStringLiteral("BL_")).value(0);
    CHK("升级包文件名一致", QFileInfo(gFw).fileName() == QFileInfo(cFw).fileName());
    CHK("Boot 镜像文件名一致", QFileInfo(gBl).fileName() == QFileInfo(cBl).fileName());
    QByteArray bFw = readAll(gFw), cFwBytes = readAll(cFw);
    QByteArray bBl = readAll(gBl), cBlBytes = readAll(cBl);
    CHK("升级包逐字节一致", !bFw.isEmpty() && (bFw == cFwBytes));
    CHK("Boot 镜像逐字节一致", !bBl.isEmpty() && (bBl == cBlBytes));
    CHK("回执关键字段一致",
        receiptCanonical(out.receipt) ==
        receiptCanonical(cliOut + QStringLiteral("/_pack_receipt.txt")));
    /* 注入字节核对：44 4E 4C 42 03 FF FF FF @ bootSize-8 */
    CHK("Boot 注入 8B 正确",
        bBl.mid(bBl.size() - 8, 8) == QByteArray::fromHex("444E4C4203FFFFFF"));

    /* ---- 4. verify / info / inject ---- */
    PackOutcome v = PackController::verify(out.fwPath, QStringLiteral("f407vg"), true);
    CHK("verify 严格通过", v.ok && v.hostOk);
    CHK("verify report 有头字段", v.report.contains(QStringLiteral("fwCrc32")));
    PackOutcome i = PackController::verify(out.fwPath, QStringLiteral("f407vg"), false);
    CHK("info 宽松通过", i.ok && i.hostOk);
    PackOutcome vBad = PackController::verify(out.fwPath, QStringLiteral("f103rc"), true);
    CHK("verify 平台不符被拒", !vBad.ok);

    PackOutcome inj = PackController::inject(p, bootBin,
                                             guiOut + QStringLiteral("/_inject_only.bin"));
    CHK("boot-inject 成功", inj.ok && inj.nodeOk);
    CHK("inject 回读与 CLI 镜像逐字节一致",
        readAll(guiOut + QStringLiteral("/_inject_only.bin")) == cBlBytes);
    (void)QFile::remove(guiOut + QStringLiteral("/_inject_only.bin"));

    /* ---- 4.5 生产烧录合并镜像（Boot + APP_INFO A/B 槽头 + APP 区） ---- */
    PackOutcome m = PackController::merge(p);
    CHK("merge 成功", m.ok);
    CHK("merge 自动命名",
        QFileInfo(m.mergePath).fileName() == QStringLiteral("MERGE_f407vg_N3_v1.2.bin"));
    CHK("merge layout 有地址布局", m.layout.contains(QStringLiteral("APP_INFO A")));
    CHK("merge 四处 nodeId 一致", m.nodeCross.contains(QStringLiteral("四处一致")));
    {
        QByteArray mi = readAll(m.mergePath);
        CHK("merge 长度 512 KB", mi.size() == 0x80000);
        CHK("merge Boot 区 = CLI 注入镜像", mi.mid(0, 32768) == cBlBytes);
        CHK("merge A 槽头 = 升级包头", mi.mid(0x8000, 36) == cFwBytes.left(36));
        CHK("merge B 槽头 = A 槽头", mi.mid(0xA000, 36) == mi.mid(0x8000, 36));
        CHK("merge APP 数据 = 升级包固件",
            mi.mid(0x20000, cFwBytes.size() - 36) == cFwBytes.mid(36));
        CHK("merge APP 空洞全 FF",
            mi.mid(0x20000 + cFwBytes.size() - 36, 8) == QByteArray(8, '\xFF'));
        CHK("merge APP_INFO 空洞全 FF",
            mi.mid(0x8000 + 36, 8) == QByteArray(8, '\xFF'));
    }
    PackOutcome mv = PackController::mergeVerify(m.mergePath,
                                                  QStringLiteral("f407vg"), 3);
    CHK("mergeVerify 通过", mv.ok && mv.layout.contains(QStringLiteral("APP_INFO A")));
    PackOutcome mvBad = PackController::mergeVerify(m.mergePath,
                                                    QStringLiteral("f407vg"), 7);
    CHK("mergeVerify nodeId 不符被拒", !mvBad.ok);
    (void)QFile::remove(m.receipt);
    (void)QFile::remove(m.mergePath);

    /* ---- 5. 错误路径 / 不产半成品 ---- */
    PackParams bad = p;
    bad.nodeId = 9;
    bad.outDir = emptyDir;
    PackOutcome e1 = PackController::pack(bad);
    CHK("nodeId=9 被拒", !e1.ok && (e1.code == 4));
    CHK("非法参数不产半成品", dirFiles(emptyDir).isEmpty());

    PackParams bad2 = p;
    bad2.appPath = emptyDir + QStringLiteral("/none.bin");
    bad2.outDir = emptyDir;
    PackOutcome e2 = PackController::pack(bad2);
    CHK("app 不存在被拒", !e2.ok && (e2.code == 3));
    CHK("输入错误仍不产半成品", dirFiles(emptyDir).isEmpty());

    PackParams noForce = p;
    noForce.force = false;
    PackOutcome e3 = PackController::pack(noForce);
    CHK("no-force 拒绝覆盖", !e3.ok && (e3.code == 8));
    CHK("no-force 原产物未被改动", readAll(gFw) == cFwBytes);

    printf("\ngui_compat_test: %d PASS, %d FAIL\n", s_pass, s_fail);
    return (s_fail == 0) ? 0 : 1;
}
