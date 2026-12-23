/**
 * @file    CanWorker.cpp
 * @brief   CAN 工作线程 + 协议状态机宿主实现
 * @note    timeBeginPeriod(1) 把 Windows 定时器精度提到 1 ms；主循环
 *          WaitForSingleObject(evt, 1) / msleep(1) 保证 tick() 每 ~1 ms 执行一次。
 */
#include <windows.h>
#include <string.h>
#include <QMetaType>
#include <QMutexLocker>
#include "CanWorker.h"
#include "PcanDriver.h"
#include "CanalystDriver.h"
#include "ProtoDefs.h"

CanWorker::Command::Command()
    : type(CmdStop), text(), u32(0U), bytes()
{
}

CanWorker::CanWorker(QObject *parent)
    : QThread(parent), m_driver(new PcanDriver()), m_ctrl(0),
      m_stop(false), m_rawEnabled(false),
      m_evt(0), m_lastStatsMs(0U)
{
    qRegisterMetaType<QByteArray>("QByteArray");
    qRegisterMetaType<quint64>("quint64");
    qRegisterMetaType<QList<DeviceRow> >("QList<DeviceRow>");
    m_ctrl = new UpgradeController(this);
}

CanWorker::~CanWorker()
{
    Command c;
    c.type = CmdStop;
    postCommand(c);
    stop();
    delete m_driver;
    m_driver = 0;
}

UpgradeController *CanWorker::controller() const
{
    return m_ctrl;
}

void CanWorker::postCommand(const Command &cmd)
{
    QMutexLocker locker(&m_mutex);
    m_queue.enqueue(cmd);
}

bool CanWorker::takeCommand(Command *out)
{
    QMutexLocker locker(&m_mutex);
    if (m_queue.isEmpty()) {
        return false;
    }
    *out = m_queue.dequeue();
    return true;
}

void CanWorker::emitError(const QString &msg)
{
    emit errorOccurred(msg);
}

void CanWorker::loadAndScan(const QString &dllPath)
{
    Command c;
    c.type = CmdLoad;
    c.text = dllPath;
    postCommand(c);
    c.type = CmdScan;
    c.text.clear();
    c.u32  = 0U;
    c.bytes.clear();
    postCommand(c);
}

void CanWorker::stop()
{
    {
        QMutexLocker locker(&m_mutex);
        m_stop = true;
    }
    wait(2000);
}

void CanWorker::sinkSendFrame(quint32 id, const quint8 *data, quint8 dlc)
{
    CanFrame f;
    QString err;
    if ((dlc < 2U) || (dlc > 8U)) {
        emitError(QString("协议层请求发送非法 DLC=%1").arg((int)dlc));
        return;
    }
    f.id  = id;
    f.dlc = dlc;
    memcpy(f.data, data, (size_t)dlc);
    if (!m_driver->write(f, &err)) {
        emitError(err);
    }
}

void CanWorker::drainReceive(quint32 now)
{
    CanFrame f;
    int i;
    /* 一次最多抽 64 帧，避免长时间占住循环 */
    for (i = 0; i < 64; i++) {
        QString err;
        if (!m_driver->read(&f, &err)) {
            if (!err.isEmpty()) {
                emitError(err);
            }
            break;   /* 队列空或出错 */
        }
        /* 基础过滤：扩展帧 / 遥控帧 / 状态帧 / DLC<2 一律丢弃 */
        if (((f.flags & PCAN_MESSAGE_EXTENDED) != 0U) ||
            ((f.flags & PCAN_MESSAGE_RTR) != 0U) ||
            ((f.flags & PCAN_MESSAGE_STATUS) != 0U) ||
            (f.dlc < 2U) || (f.dlc > 8U)) {
            continue;
        }
        m_ctrl->onFrame(f.id, f.data, f.dlc, now);
        if (m_rawEnabled) {
            QByteArray ba(reinterpret_cast<const char *>(f.data), (int)f.dlc);
            emit frameReceived(f.id, f.dlc, ba, f.tsUs);
        }
    }
}

void CanWorker::handleCommand(const Command &cmd, quint32 now)
{
    QString err;
    switch (cmd.type) {
    case CmdSelectDevice: {
        /* 切换驱动：先断开旧设备，再创建新的驱动实例（仅本线程持有） */
        m_ctrl->connectionLost();
        m_driver->unload();
        delete m_driver;
        m_driver = (cmd.u32 == (quint32)CanDevCanalyst2)
                 ? static_cast<ICanDriver *>(new CanalystDriver())
                 : static_cast<ICanDriver *>(new PcanDriver());
        m_evt = 0;
        emit driverReady(true, QString("已切换到 %1 驱动").arg(m_driver->deviceName()));
        break;
    }
    case CmdLoad:
        if (m_driver->load(cmd.text, &err)) {
            emit driverReady(true, QString("%1 已加载（%2）")
                             .arg(cmd.text).arg(m_driver->deviceName()));
        } else {
            emit driverReady(false, err);
        }
        break;
    case CmdScan: {
        QVector<CanChannelInfo> list = m_driver->scanChannels();
        QStringList labels;
        QList<int>  handles;
        QList<bool> avail;
        int i;
        for (i = 0; i < list.size(); i++) {
            labels << list[i].label;
            handles << (int)list[i].handle;
            avail << list[i].available;
        }
        emit scanDone(labels, handles, avail);
        break;
    }
    case CmdOpen:
        if (m_driver->openChannel(cmd.u32, &err)) {
            m_ctrl->setChannel(cmd.u32, cmd.text);
            m_evt = m_driver->receiveEvent();
            emit channelOpened(true, QString("通道已打开，250 Kbps"));
        } else {
            m_evt = 0;
            emit channelOpened(false, err);
        }
        break;
    case CmdClose:
        m_ctrl->connectionLost();
        m_driver->close();
        m_evt = 0;
        break;
    case CmdReset:
        if (!m_driver->reset(&err)) {
            emitError(err);
        }
        break;
    case CmdWrite: {
        CanFrame f;
        int n = cmd.bytes.size();
        if ((n < 2) || (n > 8)) {
            emitError(QString("发送帧 DLC 非法: ") + QString::number(n));
            break;
        }
        f.id  = BL_ID_BROADCAST;
        f.dlc = (quint8)n;
        memcpy(f.data, cmd.bytes.constData(), (size_t)n);
        if (!m_driver->write(f, &err)) {
            emitError(err);
        }
        break;
    }
    case CmdSetPackage:
        if (!m_ctrl->loadPackage(cmd.text, &err)) {
            emitError(err);
        }
        break;
    case CmdBeginHandshake:  m_ctrl->beginHandshake();   break;
    case CmdRehandshake:     m_ctrl->rehandshake();      break;
    case CmdRefreshEnum:     m_ctrl->refreshEnum();      break;
    case CmdSelectNode:      m_ctrl->selectNode((quint8)cmd.u32); break;
    case CmdQueryInfo:       m_ctrl->queryInfo();                 break;
    case CmdDiag:            m_ctrl->sendDiagnostic();            break;
    case CmdStartUpgrade:    m_ctrl->startUpgrade();     break;
    case CmdAbort:           m_ctrl->abortUpgrade();     break;
    case CmdConfirmReboot:    m_ctrl->confirmReboot();    break;
    case CmdConnLost:        m_ctrl->connectionLost();    break;
    case CmdRawFrame:        m_rawEnabled = (cmd.u32 != 0U); break;
    case CmdStop:
    default:
        break;
    }
    (void)now;
}

void CanWorker::run()
{
    Command cmd;
    UINT period = 1U;
    timeBeginPeriod(period);

    for (;;) {
        quint32 now = (quint32)GetTickCount();   /* 32 位天然回绕，差值比较安全 */
        {
            QMutexLocker locker(&m_mutex);
            if (m_stop) {
                break;
            }
        }
        m_ctrl->setClock(now);
        if (takeCommand(&cmd)) {
            if (cmd.type == CmdStop) {
                break;
            }
            handleCommand(cmd, now);
        }
        if (m_driver->isOpen()) {
            if (m_evt != 0) {
                DWORD w = WaitForSingleObject((HANDLE)m_evt, 1U);
                if (w == WAIT_FAILED) {
                    msleep(1U);   /* 驱动返回伪句柄时退化为 1 ms 轮询，避免空转 */
                }
            } else {
                msleep(1U);
            }
            drainReceive(now);
        } else {
            msleep(1U);
        }
        m_ctrl->tick(now);
        if ((quint32)(now - m_lastStatsMs) >= 100U) {
            m_lastStatsMs = now;
            emit busStats(m_driver->rxCount(), m_driver->txCount(),
                          m_driver->errorCount());
        }
    }
    m_driver->close();
    m_driver->unload();
    timeEndPeriod(period);
}
