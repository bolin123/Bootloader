/**
 * @file    qt_compat_test.cpp
 * @brief   交叉验收：用上位机真实 FirmwarePackage::load() 加载 blpack 产出的包
 * @note    方案 v1.0 §6.2 / §9 P1 硬验收 3。避免「core 自己生成、core 自己校验」的闭环盲区。
 *          用法：qt_compat_test.exe <f407包> [f103包]
 */
#include <QCoreApplication>
#include <QString>
#include <QByteArray>
#include <stdio.h>
#include "FirmwarePackage.h"
#include "Crc32.h"
#include "ProtoDefs.h"

static int s_pass = 0;
static int s_fail = 0;

#define CHK(name, cond) do {                                                    \
        if (cond) { s_pass++; }                                                  \
        else { s_fail++; printf("FAIL: %s (line %d)\n", (name), __LINE__); }      \
    } while (0)

static void check_package(const QString &path, quint32 expectLoadAddr,
                          quint8 expectNode, const char *tag)
{
    FirmwarePackage pkg;
    PackageInfo info;
    bool ok = pkg.load(path, &info);
    char msg[256];

    (void)snprintf(msg, sizeof(msg), "%s FirmwarePackage::load", tag);
    CHK(msg, ok);
    if (!ok) {
        printf("   error = %s\n", qPrintable(info.error));
        return;
    }
    CHK("valid flag", info.valid);
    (void)snprintf(msg, sizeof(msg), "%s nodeId", tag);
    CHK(msg, info.nodeId == expectNode);
    (void)snprintf(msg, sizeof(msg), "%s loadAddr", tag);
    CHK(msg, info.loadAddr == expectLoadAddr);
    /* devType 由文件名 FW_DTxx_ 推导，兼容 0 号通配包（DT00） */
    {
        QString base = path.mid(path.lastIndexOf('/') + 1);
        int dp = base.indexOf(QStringLiteral("FW_DT"));
        bool conv = false;
        quint16 expectDev = 5U;
        char dm[256];
        if ((dp >= 0) && (base.size() >= dp + 7)) {
            quint16 v = base.mid(dp + 5, 2).toUShort(&conv, 10);
            if (conv) { expectDev = v; }
        }
        (void)snprintf(dm, sizeof(dm), "%s devType==文件名 DT 编码", tag);
        CHK(dm, conv && (info.devType == expectDev));
    }
    CHK("version 1.2 (two fields)", info.version == QString("1.2"));
    CHK("verMajor/Minor + 保留字节", (info.verMajor == 1U) && (info.verMinor == 2U) &&
                                    (info.reserved == 0U));
    CHK("TargetVer = (major<<8)|minor",
        (quint16)((info.verMajor << 8U) | info.verMinor) == 0x0102U);
    CHK("hwVer 2", info.hwVer == 2U);
    CHK("sn 0x1234", info.sn == 0x1234UL);
    CHK("flags VALID", info.flags == 0x00000001UL);
    CHK("fwSize == firmware().size()",
        info.fwSize == (quint32)pkg.firmware().size());
    CHK("fwSize 8B aligned", (info.fwSize % BL_FW_ALIGN) == 0U);
    CHK("fwCrc32 == crc32Calc(firmware())",
        info.fwCrc32 == crc32Calc(
            reinterpret_cast<const quint8 *>(pkg.firmware().constData()),
            (size_t)pkg.firmware().size()));
    CHK("padding tail 0xFF",
        (quint8)pkg.firmware().at((int)pkg.firmware().size() - 1) == 0xFFU);

    /* 文件名中的 fwCrc32 必须与头内一致（M-05 命名规则） */
    {
        QString base = path.mid(path.lastIndexOf('/') + 1);
        int under = base.lastIndexOf('_');
        int dot = base.lastIndexOf('.');
        bool conv = false;
        if ((under > 0) && (dot > under + 1)) {
            quint32 nameCrc = base.mid(under + 1, dot - under - 1).toUInt(&conv, 16);
            CHK("filename CRC32 == head fwCrc32", conv && (nameCrc == info.fwCrc32));
        } else {
            CHK("filename has CRC32 suffix", false);
        }
    }
    printf("  %s: nodeId=%u devType=%u ver=%s fwSize=%u fwCrc32=0x%08X loadAddr=0x%08X\n",
           tag, (unsigned)info.nodeId, (unsigned)info.devType,
           qPrintable(info.version), (unsigned)info.fwSize,
           (unsigned)info.fwCrc32, (unsigned)info.loadAddr);
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);

    if (argc < 2) {
        printf("usage: qt_compat_test <f407 package> [f103 package]\n");
        return 2;
    }
    CHK("crcSelfTest", crcSelfTest());
    check_package(QString::fromLocal8Bit(argv[1]), BL_APP_START_F407, 3U, "F407");
    if (argc >= 3) {
        check_package(QString::fromLocal8Bit(argv[2]), BL_APP_START_F103, 8U, "F103");
    }
    printf("\nqt_compat_test: %d PASS, %d FAIL\n", s_pass, s_fail);
    return (s_fail == 0) ? 0 : 1;
}
