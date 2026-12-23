/**
 * @file    FirmwarePackage.h
 * @brief   mergeBin 合并包解析（P1 基础版，P2 补校验链）
 * @note    方案 v1.0 §5.6。包布局 [36B blImageHead_t][补齐后的 bin]
 */
#ifndef FIRMWARE_PACKAGE_H
#define FIRMWARE_PACKAGE_H

#include <QString>
#include <QByteArray>

struct PackageInfo {
    quint8   nodeId;
    quint16  devType;
    quint8   hwVer;
    quint8   verMajor;
    quint8   verMinor;
    quint8   reserved;    /* 头偏移 26：保留字节，不属于版本号（旧包可能为 3） */
    quint32  sn;
    quint32  flags;
    QString  version;      /* "major.minor" —— 全工程统一两位版本号 */
    quint32  fwSize;
    quint32  fwCrc32;
    quint32  loadAddr;
    bool     valid;
    QString  error;
    PackageInfo();
};

class FirmwarePackage
{
public:
    /** 读文件、校验头、重算 CRC32；失败时 out->error 带原因 */
    bool load(const QString &path, PackageInfo *out);

    /** 去头后的固件数据（供 P3 分块） */
    const QByteArray &firmware() const;

private:
    QByteArray m_firmware;
};

#endif /* FIRMWARE_PACKAGE_H */
