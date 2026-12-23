/**
 * @file    PcanDriver.h
 * @brief   PCANBasic.dll 动态加载与通道/收发封装（P1）
 * @note    方案 v1.0 §2.2 / §5.1。纯 C++ 类，不使用 Q_OBJECT/moc，
 *          Qt 信号由 CanWorker 承担；便于 PC 侧用轻量桩编译验证。
 *          本类是 worker 线程内唯一持有 CAN 句柄的对象。
 */
#ifndef PCAN_DRIVER_H
#define PCAN_DRIVER_H

#include <QtGlobal>
#include <QString>
#include <QVector>
#include "PCANBasic.h"
#include "ICanDriver.h"

class QLibrary;

class PcanDriver : public ICanDriver
{
public:
    /** 内部帧表示（统一到抽象层 CanFrame，保留旧名字兼容既有测试） */
    typedef CanFrame Frame;

    /** 通道扫描结果 */
    struct ChannelInfo {
        TPCANHandle handle;
        quint32     deviceNumber;
        QString     label;
        bool        available;
        TPCANStatus lastStatus;
        ChannelInfo();
    };

    enum Result {
        Ok = 0,
        LibNotLoaded,
        LibLoadFailed,
        SymbolMissing,
        NotOpen,
        OpenFailed,
        WriteFailed,
        ReadFailed,
        ReadEmpty,
        ResetFailed,
        BadParam
    };

    PcanDriver();
    ~PcanDriver();

    /* ---- ICanDriver ---- */
    QString deviceName() const Q_DECL_OVERRIDE;
    QString defaultDll() const Q_DECL_OVERRIDE;
    QVector<CanChannelInfo> scanChannels() Q_DECL_OVERRIDE;
    bool openChannel(quint32 handle, QString *err = 0) Q_DECL_OVERRIDE;

    /** 加载 dll 并解析全部符号；失败时 err 带可读原因 */
    bool load(const QString &dllPath, QString *err = 0);
    void unload();
    bool isLoaded() const;
    bool isOpen() const;
    TPCANHandle handle() const;

    /** 最近一次 PCAN API 错误文本（CAN_GetErrorText 结果） */
    QString lastErrorText() const;

    /**
     * 扫描 PCAN_USBBUS1~8：逐个试 CAN_Initialize(PCAN_BAUD_250K)，
     * 成功后立即 CAN_Uninitialize 释放；不占用通道、不改变总线状态。
     */
    QVector<ChannelInfo> scan();

    bool open(TPCANHandle ch, TPCANBaudrate baud, QString *err = 0);
    void close();

    /** 发送标准数据帧；dlc 必须 1..8（协议层要求 2~8） */
    bool write(const Frame &f, QString *err = 0);

    /** 读取一帧；false + err 为空 = 队列空（PCAN_ERROR_QRCVEMPTY） */
    bool read(Frame *out, QString *err = 0);

    bool reset(QString *err = 0);

    /** PCAN_RECEIVE_EVENT 句柄，供 CanWorker 的 WaitForSingleObject；失败返回 0 */
    void *receiveEvent() const;

    quint32 rxCount() const;
    quint32 txCount() const;
    quint32 errorCount() const;

private:
    typedef TPCANStatus (__stdcall *PfnInitialize)(TPCANHandle, TPCANBaudrate,
                                                  TPCANType, DWORD, WORD);
    typedef TPCANStatus (__stdcall *PfnUninitialize)(TPCANHandle);
    typedef TPCANStatus (__stdcall *PfnReset)(TPCANHandle);
    typedef TPCANStatus (__stdcall *PfnGetStatus)(TPCANHandle);
    typedef TPCANStatus (__stdcall *PfnRead)(TPCANHandle, TPCANMsg *, TPCANTimestamp *);
    typedef TPCANStatus (__stdcall *PfnWrite)(TPCANHandle, TPCANMsg *);
    typedef TPCANStatus (__stdcall *PfnGetValue)(TPCANHandle, TPCANParameter, void *, DWORD);
    typedef TPCANStatus (__stdcall *PfnSetValue)(TPCANHandle, TPCANParameter, void *, DWORD);
    typedef TPCANStatus (__stdcall *PfnGetErrorText)(TPCANStatus, WORD, char *);

    QLibrary   *m_lib;
    PfnInitialize   m_pfnInit;
    PfnUninitialize m_pfnUninit;
    PfnReset        m_pfnReset;
    PfnGetStatus    m_pfnGetStatus;
    PfnRead         m_pfnRead;
    PfnWrite        m_pfnWrite;
    PfnGetValue     m_pfnGetValue;
    PfnSetValue     m_pfnSetValue;
    PfnGetErrorText m_pfnGetErrorText;

    TPCANHandle   m_handle;
    TPCANBaudrate m_baud;
    bool          m_open;
    QString       m_lastErrorText;
    quint32       m_rxCount;
    quint32       m_txCount;
    quint32       m_errorCount;

    bool resolveAll(QString *err);
    QString statusText(TPCANStatus st);
    void setError(QString *err, const QString &text);
    static void clearError(QString *err);

    PcanDriver(const PcanDriver &);
    PcanDriver &operator=(const PcanDriver &);
};

#endif /* PCAN_DRIVER_H */
