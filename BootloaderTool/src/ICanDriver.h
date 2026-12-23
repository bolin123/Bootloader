/**
 * @file    ICanDriver.h
 * @brief   CAN 调试工具抽象层：PCAN 与 CANalyst-2 共用同一套收发接口
 * @note    CanFrame.flags 沿用 PCANBasic.h 的 MSGTYPE 语义
 *          (STANDARD=0x00 / RTR=0x01 / EXTENDED=0x02 / STATUS=0x80)，
 *          这样 CanWorker 的基础过滤逻辑两种设备完全一致。
 *          所有接口只在 CanWorker 线程内调用，本类不使用 Q_OBJECT/moc。
 */
#ifndef I_CAN_DRIVER_H
#define I_CAN_DRIVER_H

#include <QtGlobal>
#include <QString>
#include <QVector>
#include <string.h>

/** 统一 CAN 帧表示 */
struct CanFrame {
    quint32 id;
    quint8  dlc;
    quint8  flags;      /* PCAN MSGTYPE 语义，见文件头说明 */
    quint8  data[8];
    quint64 tsUs;       /* 时间戳，微秒 */
    CanFrame() : id(0U), dlc(0U), flags(0U), tsUs(0U)
    {
        memset(data, 0, sizeof(data));
    }
};

/** 统一通道扫描结果；handle 由具体驱动自行编码 */
struct CanChannelInfo {
    quint32 handle;
    QString label;
    bool    available;
    CanChannelInfo() : handle(0U), label(), available(false) {}
};

/* 与 PCANBasic.h 的 PCAN_MESSAGE_* 同值，驱动层不依赖具体厂商头文件 */
#define CAN_FLAG_STANDARD 0x00U
#define CAN_FLAG_RTR      0x01U
#define CAN_FLAG_EXTENDED 0x02U
#define CAN_FLAG_STATUS   0x80U

/** 支持的 CAN 调试工具 */
enum CanDeviceType {
    CanDevPcan      = 0,
    CanDevCanalyst2 = 1
};

/**
 * CANalyst-2 通道 handle 编码：0x0004IICC
 *   高 16 位 0x0004 = VCI_USBCAN2(4)，II = 设备索引，CC = CAN 通道索引
 * 与 PCAN 的 0x51~0x58 不冲突，且小于 0x7FFFFFFF，可安全走 QList<int>。
 */
#define CANALYST_DEV_TYPE     4U
#define CANALYST_HANDLE_BASE  0x00040000U
#define CANALYST_MAX_DEV      1U     /* 同时只接 1 台 CANalyst-2 */
#define CANALYST_MAX_CHANNEL  2U     /* CAN0 / CAN1 */

inline quint32 canalystMakeHandle(quint32 devInd, quint32 canInd)
{
    return CANALYST_HANDLE_BASE | ((devInd & 0xFFU) << 8) | (canInd & 0xFFU);
}
inline bool canalystIsHandle(quint32 h)
{
    return (h & 0xFFFF0000U) == CANALYST_HANDLE_BASE;
}
inline quint32 canalystDevInd(quint32 h) { return (h >> 8) & 0xFFU; }
inline quint32 canalystCanInd(quint32 h) { return h & 0xFFU; }

/**
 * CAN 驱动抽象接口。
 * load/scanChannels/openChannel 由 CanWorker 的命令队列驱动；
 * read 返回 false 且 err 为空表示接收队列空（不是错误）。
 */
class ICanDriver
{
public:
    virtual ~ICanDriver() {}

    virtual QString deviceName() const = 0;
    virtual QString defaultDll() const = 0;

    virtual bool load(const QString &dllPath, QString *err = 0) = 0;
    virtual void unload() = 0;
    virtual bool isLoaded() const = 0;
    virtual bool isOpen() const = 0;

    virtual QVector<CanChannelInfo> scanChannels() = 0;
    virtual bool openChannel(quint32 handle, QString *err = 0) = 0;
    virtual void close() = 0;

    virtual bool write(const CanFrame &f, QString *err = 0) = 0;
    virtual bool read(CanFrame *out, QString *err = 0) = 0;
    virtual bool reset(QString *err = 0) = 0;

    /** Win32 接收事件句柄；返回 0 表示退化成 1 ms 轮询 */
    virtual void *receiveEvent() const = 0;

    virtual quint32 rxCount() const = 0;
    virtual quint32 txCount() const = 0;
    virtual quint32 errorCount() const = 0;
};

#endif /* I_CAN_DRIVER_H */
