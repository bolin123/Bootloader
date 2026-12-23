/**
 * @file    UpgradeController.h
 * @brief   上位机协议状态机（P2~P4 完整实现）
 * @note    方案 v1.0 §2.3 / §4 / §5；帧格式严格对齐 bl_fsm.c、bl_can.c。
 *
 * 线程模型：本对象由 CanWorker 在 worker 线程内直接调用（onFrame()/tick()），
 * 不使用槽/事件循环，避免 QThread 对象归属 UI 线程导致的跨线程延迟；
 * 发帧经 ICanSink 直接回调，协议状态与高精度定时全部留在 worker。
 * 面向 UI 的信息一律用信号（Qt 自动 QueuedConnection）。
 */
#ifndef UPGRADE_CONTROLLER_H
#define UPGRADE_CONTROLLER_H

#include <QObject>
#include <QString>
#include <QList>
#include <QByteArray>
#include "FirmwarePackage.h"

/** 发帧出口：由 CanWorker 实现，在 worker 线程内直接调用 */
class ICanSink
{
public:
    virtual ~ICanSink() {}
    virtual void sinkSendFrame(quint32 id, const quint8 *data, quint8 dlc) = 0;
};

/** 0x82 枚举出的在线设备行 */
struct DeviceRow
{
    quint8  nodeId;
    quint16 devType;
    quint8  hwVer;
    quint8  verMajor;
    quint8  verMinor;
    quint8  reserved;   /* 0x82 帧第 6 字节：保留，不属于版本号 */
    quint16 snL;
    DeviceRow();
};
Q_DECLARE_METATYPE(DeviceRow)

class UpgradeController : public QObject
{
    Q_OBJECT
public:
    enum State {
        S0_Disconnected = 0,
        S1_Handshake,
        S2_Ready,
        S3_Transfer,
        S4_Confirm,
        S5_Finished,
        SE_Error
    };

    /** S3 内部子阶段 */
    enum Phase {
        PH_NONE = 0,
        PH_WAIT_READY,     /* 已发 0x04，等 0x84/0x85 */
        PH_GET_INFO,       /* 应答 0x85 → 0x05 */
        PH_TRANSFER,       /* 0x86 → 0x07×8 → 0x87 */
        PH_WAIT_RESULT     /* 收齐块，等 0x88 */
    };

    explicit UpgradeController(ICanSink *sink, QObject *parent = 0);

    State state() const;
    Phase phase() const;

    /* ---- 仅 worker 线程调用（由 CanWorker 命令队列转调） ---- */
    /** 由 CanWorker 在每轮循环/命令前注入统一的 32 位毫秒时钟 */
    void setClock(quint32 now);
    void setChannel(quint32 handle, const QString &label);
    bool loadPackage(const QString &path, QString *err);
    void beginHandshake();
    void rehandshake();
    void refreshEnum();
    void selectNode(quint8 nodeId);
    void queryInfo();       /* 手动 0x03 查询当前 APP 版本（单播通路判据） */
    void sendDiagnostic();  /* 0x0E @0x09F 读设备诊断快照（不依赖单播通路） */
    void startUpgrade();
    void abortUpgrade();
    void confirmReboot();
    void connectionLost();

    /** 收到一帧（已由 CanWorker 做基础过滤）。now = 32 位毫秒时钟 */
    void onFrame(quint32 id, const quint8 *data, quint8 dlc, quint32 now);
    /** 主循环每 1 ms 调用一次 */
    void tick(quint32 now);

signals:
    void stateChanged(int state, const QString &hint);
    void logLine(int level, const QString &text);
    void csvRow(const QString &row);
    void deviceList(const QList<DeviceRow> &devices);
    void deviceInfo(quint8 nodeId, quint16 devType, quint8 hwVer,
                     int verMajor, int verMinor,
                     quint32 fwSize, quint32 fwCrc32);
    void packageInfo(const QString &kv);      /* 分号分隔的键值串，供 UI 展示 */
    void progress(int doneBlocks, int totalBlocks, double rateKBs,
                  int retries, int etaSec);
    void detailText(const QString &text);
    void sessionInfo(quint32 token, quint8 nodeId, const QString &channel);
    void handshakeCountdown(int remainSec);
    void requestRebootConfirm(quint32 recvSize);
    void resultCode(quint8 code, const QString &text);
    void heartbeatInfo(int activeCh, bool consistent);
    void busStats(quint32 rx, quint32 tx, quint32 errors);
    void sessionSummary(const QString &text);

private:
    /* ---- 发帧 ---- */
    void send(quint32 id, const quint8 *data, quint8 dlc);
    void sendCmd(quint8 cmd, const quint8 *payload, quint8 len);
    void sendBroadcast(quint8 cmd, const quint8 *payload, quint8 len);
    void sendTerminate();
    void sendEnum();
    void sendInfoQuery();
    void sendNotify();
    void sendInfoReply(quint8 sub);
    void sendHeartbeat();
    void sendReboot();
    void sendAbort();
    void enqueueDataFrames(quint32 offset, quint8 startSeq);
    void flushTxQueue(quint32 now);

    /* ---- 状态 ---- */
    void setState(State st, const QString &hint);
    void setPhase(Phase ph);
    void fail(const QString &text, quint8 code = 0xFFU);
    void finish(const QString &text);
    void resetSession(bool keepPackage);
    quint32 newToken();

    /* ---- 帧处理 ---- */
    void handleEnumReply(quint32 id, const quint8 *d, quint8 dlc, quint32 now);
    void handleInfoReport(const quint8 *d, quint8 dlc);
    void handleReady(const quint8 *d, quint8 dlc);
    void handleInfoRequest(const quint8 *d, quint8 dlc);
    void handleDataRequest(const quint8 *d, quint8 dlc, quint32 now);
    void handleBlockAck(const quint8 *d, quint8 dlc, quint32 now);
    void handleResult(const quint8 *d, quint8 dlc, quint32 now);
    void handleHeartbeatAck(const quint8 *d, quint8 dlc);
    void handleDiagReport(const quint8 *d, quint8 dlc);
    void publishDevices();
    /** 本轮 0x02 收集窗口到期：老化掉线设备、一次性发布列表、S1 就绪判定 */
    void finishEnumRound();
    void emitDetail(quint32 offset, quint8 seq, quint16 blockCrc);

    /* ---- 日志 / CSV ---- */
    void log(int level, const QString &text);
    void csv(int level, const QString &dir, quint32 canId, const QString &cmd,
             quint32 offset, int seq, quint16 blockCrc, int retry,
             const QString &detail);
    void flushBlockLog(quint32 now);
    QString resultText(quint8 code) const;

private:
    ICanSink        *m_sink;
    State            m_state;
    Phase            m_phase;
    quint32          m_now;

    FirmwarePackage  m_pkg;
    PackageInfo      m_info;
    bool             m_pkgOk;
    QString          m_pkgPath;

    quint32          m_token;
    quint8           m_nodeId;         /* 选中设备，0 = 未选 */
    QString          m_channelLabel;
    quint32          m_channelHandle;

    QList<DeviceRow> m_devices;
    bool             m_reportFrame1;
    bool             m_reportFrame2;
    bool             m_infoReportSeen;   /* 选中后是否收到过 0x83：单播通路判据 */
    quint8           m_diag[30];        /* 0x8E 五帧拼成的 30 B 快照 */
    quint8           m_diagMask;         /* 已收到帧位图，0x1F 表示齐全 */
    bool             m_diagWait;          /* 0x0E 已发出、等待 0x8E 收齐 */
    quint32          m_diagReqMs;
    quint8           m_reportDevType, m_reportHw;
    quint8           m_reportVerMaj, m_reportVerMin, m_reportReserved;
    quint32          m_reportSizeHi, m_reportSizeLo, m_reportCrc;

    /* 定时（32 位毫秒回绕，一律用差值比较） */
    quint32 m_handshakeStart;
    quint32 m_nextBroadcastMs;
    quint32 m_nextEnumMs;
    /* 本轮 0x02 的应答收集窗口：由「首份 0x82 到达」触发（人工复位时机
       不确定，不能按 0x02 发出时刻计时），窗口内所有 0x82 一并累积，
       到期才 publish 一次，避免多设备时每收一帧就重建 UI 表格、
       或「本轮首份 0x82 清空列表」把同轮稍后到达的其它设备挤掉。 */
    quint32 m_enumWindowEnd;
    /* 本轮应答过的 nodeId 位图（bit0=nodeId1 ... bit7=nodeId8）：
       既用于窗口末老化掉线设备，也用于区分「同轮第二份同 ID 0x82」
       （真·nodeId 重复）与「新一轮同 ID 但内容更新」。 */
    quint32 m_enumSeenMask;
    /* 每轮 0x02 枚举的「无应答探测窗口」：到期仍无 0x82 说明设备已离线，
       清空在线设备列表，避免陈旧记录一直留在 UI 上。 */
    quint32 m_enumProbeEnd;
    bool    m_enumRoundHadReply;
    /* 本轮出现「同 nodeId 但内容不同」的 0x82 → 真·多台设备共用 ID。
       仅阻止开始升级，不进 SE_Error，掉电后点「刷新设备」即自动解除。 */
    quint8  m_enumConflictId;
    /* 本轮「同 nodeId 且内容完全一致」的重复应答计数（只打一次 WARN） */
    quint8  m_enumDupSameCnt;
    quint32 m_nextHeartbeatMs;
    quint32 m_nextTxMs;
    quint32 m_lastUiMs;
    quint32 m_lastFrameMs;
    quint32 m_lastProgressMs;
    quint32 m_sessionStartMs;
    bool    m_broadcastOn;

    /* 传输上下文 */
    quint32 m_fwSize;
    quint32 m_fwCrc32;
    quint32 m_offset;
    quint8  m_startSeq;
    quint16 m_blockCrc;
    int     m_doneBlocks;
    int     m_totalBlocks;
    int     m_retries;
    int     m_hbMiss;
    int     m_hbMissLimit;   /* 达到该值判掉线；0x04 后擦除宽限期临时放宽 */
    int     m_hbCount;
    int     m_framesSent;
    quint32 m_bytesInWindow;
    quint32 m_windowStartMs;
    double  m_rateKBs;

    /* 0x07 帧发送队列（每 2 ms 发一帧） */
    struct TxFrame {
        quint32 id;
        quint8  dlc;
        quint8  data[8];
    };
    QList<TxFrame> m_txQueue;

    /* 块级日志聚合（100 ms 一次，避免 8192 块刷屏） */
    int m_pendingLogFrom;
    int m_pendingLogTo;

    quint8  m_lastResult;
    bool    m_abortSent;
    bool    m_hadReq;
    quint32 m_lastOffset;
};

#endif /* UPGRADE_CONTROLLER_H */
