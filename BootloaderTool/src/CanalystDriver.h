/**
 * @file    CanalystDriver.h
 * @brief   创芯科技 CANalyst-2（VCI_USBCAN2）驱动：ControlCAN.dll 动态加载
 * @note    与 PcanDriver 一样实现 ICanDriver；只在 CanWorker 线程内调用。
 *          250 Kbps 时序取 Qt 例程 canthread.cpp：Timing0=0x01 / Timing1=0x1C。
 *          必须使用 64 位 ControlCAN.dll（二次开发库文件/x64/ControlCAN.dll）。
 */
#ifndef CANALYST_DRIVER_H
#define CANALYST_DRIVER_H

#include "ICanDriver.h"
#include "ControlCAN.h"

class QLibrary;

class CanalystDriver : public ICanDriver
{
public:
    CanalystDriver();
    ~CanalystDriver();

    QString deviceName() const Q_DECL_OVERRIDE;
    QString defaultDll() const Q_DECL_OVERRIDE;

    bool load(const QString &dllPath, QString *err = 0) Q_DECL_OVERRIDE;
    void unload() Q_DECL_OVERRIDE;
    bool isLoaded() const Q_DECL_OVERRIDE;
    bool isOpen() const Q_DECL_OVERRIDE;

    QVector<CanChannelInfo> scanChannels() Q_DECL_OVERRIDE;
    bool openChannel(quint32 handle, QString *err = 0) Q_DECL_OVERRIDE;
    void close() Q_DECL_OVERRIDE;

    bool write(const CanFrame &f, QString *err = 0) Q_DECL_OVERRIDE;
    bool read(CanFrame *out, QString *err = 0) Q_DECL_OVERRIDE;
    bool reset(QString *err = 0) Q_DECL_OVERRIDE;
    void *receiveEvent() const Q_DECL_OVERRIDE;

    quint32 rxCount() const Q_DECL_OVERRIDE;
    quint32 txCount() const Q_DECL_OVERRIDE;
    quint32 errorCount() const Q_DECL_OVERRIDE;

    QString lastErrorText() const;

private:
    typedef DWORD (__stdcall *PfnOpenDevice)(DWORD, DWORD, DWORD);
    typedef DWORD (__stdcall *PfnCloseDevice)(DWORD, DWORD);
    typedef DWORD (__stdcall *PfnInitCAN)(DWORD, DWORD, DWORD, PVCI_INIT_CONFIG);
    typedef DWORD (__stdcall *PfnReadBoardInfo)(DWORD, DWORD, PVCI_BOARD_INFO);
    typedef ULONG (__stdcall *PfnGetReceiveNum)(DWORD, DWORD, DWORD);
    typedef DWORD (__stdcall *PfnClearBuffer)(DWORD, DWORD, DWORD);
    typedef DWORD (__stdcall *PfnStartCAN)(DWORD, DWORD, DWORD);
    typedef DWORD (__stdcall *PfnResetCAN)(DWORD, DWORD, DWORD);
    typedef ULONG (__stdcall *PfnTransmit)(DWORD, DWORD, DWORD, PVCI_CAN_OBJ, ULONG);
    typedef ULONG (__stdcall *PfnReceive)(DWORD, DWORD, DWORD, PVCI_CAN_OBJ, ULONG, INT);

    QLibrary *m_lib;
    PfnOpenDevice    m_pfnOpen;
    PfnCloseDevice   m_pfnClose;
    PfnInitCAN       m_pfnInit;
    PfnReadBoardInfo m_pfnBoardInfo;
    PfnGetReceiveNum m_pfnGetRxNum;
    PfnClearBuffer   m_pfnClearBuffer;
    PfnStartCAN      m_pfnStart;
    PfnResetCAN      m_pfnReset;
    PfnTransmit      m_pfnTransmit;
    PfnReceive       m_pfnReceive;

    DWORD   m_devType;
    DWORD   m_devInd;
    DWORD   m_canInd;
    bool    m_open;
    QString m_lastErrorText;
    quint32 m_rxCount;
    quint32 m_txCount;
    quint32 m_errorCount;

    /* 批量接收缓冲：每次 VCI_Receive 取最多 64 帧，read() 逐帧吐出 */
    enum { RxBatch = 64 };
    VCI_CAN_OBJ m_rxBuf[RxBatch];
    int         m_rxNum;
    int         m_rxPos;

    bool resolveAll(QString *err);
    void setError(QString *err, const QString &text);
    static void clearError(QString *err);
    void clearRx();
    void closeDevice();

    CanalystDriver(const CanalystDriver &);
    CanalystDriver &operator=(const CanalystDriver &);
};

#endif /* CANALYST_DRIVER_H */
