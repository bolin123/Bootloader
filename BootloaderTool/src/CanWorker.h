/**
 * @file    CanWorker.h
 * @brief   CAN 工作线程：1 ms 高精度循环 + 事件驱动收帧 + 协议状态机宿主
 * @note    方案 v1.0 §2.1 / §5.1 / §5.4。本线程独占 PcanDriver / PCANBasic.dll；
 *          UpgradeController 在本线程内被直接调用（不经槽/事件循环），
 *          20 ms 广播、2 ms 帧间隔、1 s 心跳全部由 tick() 高精度调度，
 *          不放到 UI 线程的 QTimer（Windows 默认精度 ≈15.6 ms）。
 */
#ifndef CAN_WORKER_H
#define CAN_WORKER_H

#include <QThread>
#include <QMutex>
#include <QQueue>
#include <QString>
#include <QStringList>
#include <QList>
#include <QByteArray>
#include "ICanDriver.h"
#include "PCANBasic.h"
#include "UpgradeController.h"

class CanWorker : public QThread, public ICanSink
{
    Q_OBJECT
public:
    enum CommandType {
        CmdLoad = 0,       /* text = dll 路径 */
        CmdSelectDevice,   /* u32 = CanDeviceType：切换 PCAN / CANalyst-2 驱动 */
        CmdScan,
        CmdOpen,           /* u32 = 驱动自定义通道 handle, text = 通道标签 */
        CmdClose,
        CmdReset,          /* 重置总线（诊断页二次确认后） */
        CmdStop,
        CmdWrite,          /* bytes = 帧数据（诊断保留） */
        CmdSetPackage,     /* text = 合并包路径 */
        CmdBeginHandshake,
        CmdRehandshake,
        CmdRefreshEnum,
        CmdSelectNode,     /* u32 = nodeId */
        CmdQueryInfo,      /* 手动发 0x03 查询当前 APP 版本 */
        CmdDiag,           /* 0x0E @0x09F 读设备诊断快照 */
        CmdStartUpgrade,
        CmdAbort,
        CmdConfirmReboot,
        CmdRawFrame,       /* u32 = 0/1，原始帧监视开关 */
        CmdConnLost
    };

    struct Command {
        CommandType type;
        QString     text;
        quint32     u32;
        QByteArray  bytes;
        Command();
    };

    explicit CanWorker(QObject *parent = 0);
    ~CanWorker();

    /** 线程安全地投递命令（UI 线程调用） */
    void postCommand(const Command &cmd);

    /** 加载 + 扫描一步到位（便捷入口） */
    void loadAndScan(const QString &dllPath);

    /** 协议状态机对象（UI 侧 connect 其信号；只在 worker 线程内被调用） */
    UpgradeController *controller() const;

    /** 请求线程退出并等待 */
    void stop();

    /** ICanSink：在 worker 线程内发帧 */
    void sinkSendFrame(quint32 id, const quint8 *data, quint8 dlc) Q_DECL_OVERRIDE;

signals:
    void driverReady(bool ok, const QString &msg);
    void scanDone(const QStringList &labels, const QList<int> &handles,
                  const QList<bool> &available);
    void channelOpened(bool ok, const QString &msg);
    void frameReceived(quint32 id, quint8 dlc, const QByteArray &data, quint64 tsUs);
    void errorOccurred(const QString &msg);
    void busStats(quint32 rx, quint32 tx, quint32 errors);

protected:
    void run() Q_DECL_OVERRIDE;

private:
    bool     takeCommand(Command *out);
    void     handleCommand(const Command &cmd, quint32 now);
    void     drainReceive(quint32 now);
    void     emitError(const QString &msg);

    ICanDriver        *m_driver;   /* 当前驱动，只在本线程内创建/销毁 */
    UpgradeController *m_ctrl;
    QMutex             m_mutex;
    QQueue<Command>    m_queue;
    bool               m_stop;
    bool               m_rawEnabled;
    void              *m_evt;
    quint32            m_lastStatsMs;
};

#endif /* CAN_WORKER_H */
