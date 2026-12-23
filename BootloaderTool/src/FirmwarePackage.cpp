/**
 * @file    FirmwarePackage.cpp
 * @brief   合并包头解析与 CRC 校验（P1 基础版）
 */
#include <QFile>
#include <string.h>
#include "FirmwarePackage.h"
#include "Crc32.h"
#include "ProtoDefs.h"

PackageInfo::PackageInfo()
    : nodeId(0U), devType(0U), hwVer(0U), verMajor(0U), verMinor(0U),
      reserved(0U), sn(0U), flags(0U), version(), fwSize(0U), fwCrc32(0U),
      loadAddr(0U), valid(false), error()
{
}

static quint16 rd16(const quint8 *p) { return (quint16)(p[0] | ((quint16)p[1] << 8)); }
static quint32 rd32(const quint8 *p)
{
    return (quint32)p[0] | ((quint32)p[1] << 8) |
           ((quint32)p[2] << 16) | ((quint32)p[3] << 24);
}

const QByteArray &FirmwarePackage::firmware() const
{
    return m_firmware;
}

bool FirmwarePackage::load(const QString &path, PackageInfo *out)
{
    QFile f(path);
    QByteArray all;
    const quint8 *h;
    quint16 headCrc;
    quint32 crc;

    if (out == 0) {
        return false;
    }
    *out = PackageInfo();
    m_firmware.clear();
    if (!f.open(QIODevice::ReadOnly)) {
        out->error = QString("无法打开固件包: ") + path;
        return false;
    }
    all = f.readAll();
    f.close();
    if (all.size() < (int)BL_IMAGE_HEAD_SIZE) {
        out->error = QString("文件过短，不是合法的合并包");
        return false;
    }
    h = reinterpret_cast<const quint8 *>(all.constData());

    if (rd32(h) != BL_IMAGE_MAGIC || rd16(h + 4) != BL_IMAGE_HEAD_SIZE) {
        out->error = QString("镜像头 magic/headSize 不匹配");
        return false;
    }
    headCrc = rd16(h + 6);
    {
        QByteArray tmp((const char *)h, (int)BL_IMAGE_HEAD_SIZE);
        quint8 *p = reinterpret_cast<quint8 *>(tmp.data());
        p[6] = 0U; p[7] = 0U;
        if (crc16Calc(p, BL_IMAGE_HEAD_SIZE) != headCrc) {
            out->error = QString("镜像头 headCrc 校验失败");
            return false;
        }
    }
    /* blImageHead_t 偏移（无 padding，共 36 B）：
       magic0 headSize4 headCrc6 fwSize8 fwCrc3212 loadAddr16 devType20
       nodeId22 hwVer23 verMajor24 verMinor25 保留26 保留27 sn28 flags32
       版本号统一为 major.minor 两位；偏移 26 为保留字节，不参与版本比较/显示，
       旧包该字节可能是旧版 build 号，读取后仅作兼容记录，不作为版本。 */
    out->fwSize   = rd32(h + 8);
    out->fwCrc32  = rd32(h + 12);
    out->loadAddr = rd32(h + 16);
    out->devType  = rd16(h + 20);
    out->nodeId   = h[22];
    out->hwVer    = h[23];
    out->verMajor = h[24];
    out->verMinor = h[25];
    out->reserved = h[26];   /* 兼容记录，不参与版本号 */
    out->sn       = rd32(h + 28);
    out->flags    = rd32(h + 32);
    out->version  = QString::number(h[24]) + "." + QString::number(h[25]);

    if ((out->nodeId < BL_NODE_ID_MIN) || (out->nodeId > BL_NODE_ID_MAX)) {
        out->error = QString("头内 nodeId=%1 不在 1~8 范围").arg((int)out->nodeId);
        return false;
    }
    if ((out->loadAddr != BL_APP_START_F407) && (out->loadAddr != BL_APP_START_F103)) {
        out->error = QString("loadAddr=0x%1 不是 F407/F103 的 APP 起始地址")
                         .arg(out->loadAddr, 8, 16, QChar('0'));
        return false;
    }
    if (out->fwSize > BL_APP_MAX_F407) {
        out->error = QString("fwSize 超过最大 APP 区容量");
        return false;
    }

    if ((out->fwSize == 0U) || ((out->fwSize % BL_FW_ALIGN) != 0U) ||
        ((quint32)all.size() != BL_IMAGE_HEAD_SIZE + out->fwSize)) {
        out->error = QString("fwSize 与文件长度不一致或未按 8 字节对齐");
        return false;
    }
    m_firmware = all.mid((int)BL_IMAGE_HEAD_SIZE);
    crc = crc32Calc(reinterpret_cast<const quint8 *>(m_firmware.constData()),
                    (size_t)m_firmware.size());
    if (crc != out->fwCrc32) {
        out->error = QString("固件 CRC32 不一致");
        return false;
    }
    out->valid = true;
    return true;
}
