/**
 * @file    CanalystDriver.cpp
 * @brief   创芯科技 CANalyst-2 驱动实现（ControlCAN.dll，QLibrary 动态加载）
 * @note    调用序列：VCI_OpenDevice -> VCI_ClearBuffer -> VCI_InitCAN -> VCI_StartCAN
 *          -> VCI_Transmit / VCI_Receive -> VCI_CloseDevice，与官方 Qt 例程一致。
 *          VCI_Receive 用 WaitTime=0 非阻塞，批量读入内部 FIFO，由 CanWorker 每 1 ms 抽干。
 */
#include <string.h>
#include <QLibrary>
#include "CanalystDriver.h"

static_assert(sizeof(VCI_CAN_OBJ) == 24, "VCI_CAN_OBJ layout mismatch with ControlCAN.h");
static_assert(sizeof(VCI_INIT_CONFIG) == 16, "VCI_INIT_CONFIG layout mismatch with ControlCAN.h");

/* 250 Kbps：官方 Qt 例程 canthread.cpp case 250 */
#define CANALYST_TIMING0_250K 0x01U
#define CANALYST_TIMING1_250K 0x1CU

CanalystDriver::CanalystDriver()
    : m_lib(0),
      m_pfnOpen(0), m_pfnClose(0), m_pfnInit(0), m_pfnBoardInfo(0),
      m_pfnGetRxNum(0), m_pfnClearBuffer(0), m_pfnStart(0), m_pfnReset(0),
      m_pfnTransmit(0), m_pfnReceive(0),
      m_devType(CANALYST_DEV_TYPE), m_devInd(0U), m_canInd(0U), m_open(false),
      m_lastErrorText(), m_rxCount(0U), m_txCount(0U), m_errorCount(0U),
      m_rxNum(0), m_rxPos(0)
{
    memset(m_rxBuf, 0, sizeof(m_rxBuf));
}

CanalystDriver::~CanalystDriver()
{
    unload();
}

QString CanalystDriver::deviceName() const
{
    return QString("CANalyst-2");
}

QString CanalystDriver::defaultDll() const
{
    return QString("ControlCAN.dll");
}

void CanalystDriver::clearError(QString *err)
{
    if (err != 0) {
        err->clear();
    }
}

void CanalystDriver::setError(QString *err, const QString &text)
{
    m_lastErrorText = text;
    m_errorCount++;
    if (err != 0) {
        *err = text;
    }
}

QString CanalystDriver::lastErrorText() const
{
    return m_lastErrorText;
}

bool CanalystDriver::resolveAll(QString *err)
{
    m_pfnOpen        = reinterpret_cast<PfnOpenDevice>(m_lib->resolve("VCI_OpenDevice"));
    m_pfnClose       = reinterpret_cast<PfnCloseDevice>(m_lib->resolve("VCI_CloseDevice"));
    m_pfnInit        = reinterpret_cast<PfnInitCAN>(m_lib->resolve("VCI_InitCAN"));
    m_pfnBoardInfo   = reinterpret_cast<PfnReadBoardInfo>(m_lib->resolve("VCI_ReadBoardInfo"));
    m_pfnGetRxNum    = reinterpret_cast<PfnGetReceiveNum>(m_lib->resolve("VCI_GetReceiveNum"));
    m_pfnClearBuffer = reinterpret_cast<PfnClearBuffer>(m_lib->resolve("VCI_ClearBuffer"));
    m_pfnStart       = reinterpret_cast<PfnStartCAN>(m_lib->resolve("VCI_StartCAN"));
    m_pfnReset       = reinterpret_cast<PfnResetCAN>(m_lib->resolve("VCI_ResetCAN"));
    m_pfnTransmit    = reinterpret_cast<PfnTransmit>(m_lib->resolve("VCI_Transmit"));
    m_pfnReceive     = reinterpret_cast<PfnReceive>(m_lib->resolve("VCI_Receive"));

    if ((m_pfnOpen == 0) || (m_pfnClose == 0) || (m_pfnInit == 0) ||
        (m_pfnClearBuffer == 0) || (m_pfnStart == 0) || (m_pfnReset == 0) ||
        (m_pfnTransmit == 0) || (m_pfnReceive == 0)) {
        setError(err, QString("ControlCAN.dll 缺少必需的导出符号"));
        return false;
    }
    return true;
}

bool CanalystDriver::load(const QString &dllPath, QString *err)
{
    clearError(err);
    unload();
    m_lib = new QLibrary(dllPath);
    if (!m_lib->load()) {
        setError(err, QString("加载 ControlCAN.dll 失败: ") + m_lib->errorString());
        delete m_lib;
        m_lib = 0;
        return false;
    }
    if (!resolveAll(err)) {
        unload();
        return false;
    }
    return true;
}

void CanalystDriver::unload()
{
    close();
    if (m_lib != 0) {
        if (m_lib->isLoaded()) {
            m_lib->unload();
        }
        delete m_lib;
        m_lib = 0;
    }
    m_pfnOpen = 0; m_pfnClose = 0; m_pfnInit = 0; m_pfnBoardInfo = 0;
    m_pfnGetRxNum = 0; m_pfnClearBuffer = 0; m_pfnStart = 0; m_pfnReset = 0;
    m_pfnTransmit = 0; m_pfnReceive = 0;
}

bool CanalystDriver::isLoaded() const
{
    return (m_lib != 0) && m_lib->isLoaded() && (m_pfnOpen != 0);
}

bool CanalystDriver::isOpen() const      { return m_open; }
void *CanalystDriver::receiveEvent() const { return 0; }   /* 1 ms 轮询 */
quint32 CanalystDriver::rxCount() const { return m_rxCount; }
quint32 CanalystDriver::txCount() const { return m_txCount; }
quint32 CanalystDriver::errorCount() const { return m_errorCount; }

void CanalystDriver::clearRx()
{
    m_rxNum = 0;
    m_rxPos = 0;
}

void CanalystDriver::closeDevice()
{
    if (m_pfnClose != 0) {
        (void)m_pfnClose(m_devType, m_devInd);
    }
    m_open = false;
}

QVector<CanChannelInfo> CanalystDriver::scanChannels()
{
    QVector<CanChannelInfo> out;
    quint32 dev, ch;
    if (!isLoaded()) {
        return out;
    }
    for (dev = 0U; dev < (quint32)CANALYST_MAX_DEV; dev++) {
        bool present = (m_pfnOpen(CANALYST_DEV_TYPE, dev, 0U) == STATUS_OK);
        quint32 nch = (quint32)CANALYST_MAX_CHANNEL;
        if (present) {
            VCI_BOARD_INFO bi;
            memset(&bi, 0, sizeof(bi));
            if ((m_pfnBoardInfo != 0) &&
                (m_pfnBoardInfo(CANALYST_DEV_TYPE, dev, &bi) == STATUS_OK) &&
                (bi.can_Num > 0U)) {
                nch = qMin((quint32)bi.can_Num, (quint32)CANALYST_MAX_CHANNEL);
            }
            (void)m_pfnClose(CANALYST_DEV_TYPE, dev);
        }
        for (ch = 0U; ch < nch; ch++) {
            CanChannelInfo c;
            c.handle    = canalystMakeHandle(dev, ch);
            c.label     = QString("CANalyst-2 #%1 CAN%2").arg(dev).arg(ch);
            c.available = present;
            out.append(c);
        }
    }
    return out;
}

bool CanalystDriver::openChannel(quint32 handle, QString *err)
{
    VCI_INIT_CONFIG cfg;
    clearError(err);
    if (!isLoaded()) {
        setError(err, QString("ControlCAN.dll 未加载"));
        return false;
    }
    if (!canalystIsHandle(handle)) {
        setError(err, QString("CANalyst-2 通道句柄非法: 0x") +
                QString::number(handle, 16));
        return false;
    }
    close();

    m_devType = CANALYST_DEV_TYPE;
    m_devInd  = canalystDevInd(handle);
    m_canInd  = canalystCanInd(handle);

    if (m_pfnOpen(m_devType, m_devInd, 0U) != STATUS_OK) {
        setError(err, QString("VCI_OpenDevice 失败（设备索引 %1）").arg(m_devInd));
        return false;
    }
    if (m_pfnClearBuffer(m_devType, m_devInd, m_canInd) != STATUS_OK) {
        setError(err, QString("VCI_ClearBuffer 失败"));
        closeDevice();
        return false;
    }
    memset(&cfg, 0, sizeof(cfg));
    cfg.AccCode = 0x00000000U;   /* 验收码 */
    cfg.AccMask = 0xFFFFFFFFU;   /* 全不关心 = 接收所有帧，升级应答不能被滤掉 */
    cfg.Reserved = 0U;
    cfg.Filter = 1U;             /* 单滤波模式，与官方 Qt 例程一致 */
    cfg.Timing0 = CANALYST_TIMING0_250K;
    cfg.Timing1 = CANALYST_TIMING1_250K;
    cfg.Mode = 0U;               /* 正常模式（非只听） */
    if (m_pfnInit(m_devType, m_devInd, m_canInd, &cfg) != STATUS_OK) {
        setError(err, QString("VCI_InitCAN 失败（250 Kbps）"));
        closeDevice();
        return false;
    }
    if (m_pfnStart(m_devType, m_devInd, m_canInd) != STATUS_OK) {
        setError(err, QString("VCI_StartCAN 失败"));
        closeDevice();
        return false;
    }
    clearRx();
    m_open = true;
    return true;
}

void CanalystDriver::close()
{
    if (m_open) {
        closeDevice();
    }
    clearRx();
    m_devInd = 0U;
    m_canInd = 0U;
}

bool CanalystDriver::write(const CanFrame &f, QString *err)
{
    VCI_CAN_OBJ obj;
    ULONG n;
    clearError(err);
    if (!m_open) {
        setError(err, QString("CAN 通道未打开"));
        return false;
    }
    if ((f.dlc == 0U) || (f.dlc > 8U)) {
        setError(err, QString("DLC 非法: ") + QString::number((int)f.dlc));
        return false;
    }
    if ((f.flags & (CAN_FLAG_EXTENDED | CAN_FLAG_RTR | CAN_FLAG_STATUS)) != 0U) {
        setError(err, QString("协议层只发送标准数据帧"));
        return false;
    }
    memset(&obj, 0, sizeof(obj));
    obj.ID         = (UINT)f.id;
    obj.TimeStamp  = 0U;
    obj.TimeFlag   = 0U;
    obj.SendType   = 0U;       /* 正常发送 */
    obj.RemoteFlag = 0U;
    obj.ExternFlag = 0U;
    obj.DataLen    = (BYTE)f.dlc;
    memcpy(obj.Data, f.data, (size_t)f.dlc);
    n = m_pfnTransmit(m_devType, m_devInd, m_canInd, &obj, 1UL);
    if (n != 1UL) {
        setError(err, QString("VCI_Transmit 失败（返回 %1）").arg((quint32)n));
        return false;
    }
    m_txCount++;
    return true;
}

bool CanalystDriver::read(CanFrame *out, QString *err)
{
    const VCI_CAN_OBJ *obj;
    quint8 n;
    clearError(err);
    if (!m_open) {
        setError(err, QString("CAN 通道未打开"));
        return false;
    }
    if (out == 0) {
        setError(err, QString("输出缓冲区为空"));
        return false;
    }
    if (m_rxPos >= m_rxNum) {
        ULONG got = m_pfnReceive(m_devType, m_devInd, m_canInd,
                                 m_rxBuf, (ULONG)RxBatch, 0);
        m_rxNum = (int)got;
        m_rxPos = 0;
        if (got == 0UL) {
            return false;    /* 队列空，err 保持空 */
        }
        if (got > (ULONG)RxBatch) {
            m_rxNum = 0;
            setError(err, QString("VCI_Receive 异常（返回 0x%1）")
                    .arg((quint32)got, 8, 16, QChar('0')));
            return false;
        }
    }
    obj = &m_rxBuf[m_rxPos++];
    out->id    = (quint32)obj->ID;
    out->dlc   = (quint8)obj->DataLen;
    out->flags = (quint8)((obj->ExternFlag != 0U) ? CAN_FLAG_EXTENDED : 0U) |
                 (quint8)((obj->RemoteFlag != 0U) ? CAN_FLAG_RTR : 0U);
    memset(out->data, 0, sizeof(out->data));
    n = (obj->DataLen > 8U) ? 8U : (quint8)obj->DataLen;
    memcpy(out->data, obj->Data, (size_t)n);
    /* TimeStamp 单位 0.1 ms -> 100 us */
    out->tsUs = (obj->TimeFlag == 1U) ? ((quint64)obj->TimeStamp * 100ULL) : 0ULL;
    m_rxCount++;
    return true;
}

bool CanalystDriver::reset(QString *err)
{
    clearError(err);
    if (!m_open) {
        setError(err, QString("CAN 通道未打开"));
        return false;
    }
    if (m_pfnReset(m_devType, m_devInd, m_canInd) != STATUS_OK) {
        setError(err, QString("VCI_ResetCAN 失败"));
        return false;
    }
    clearRx();
    (void)m_pfnClearBuffer(m_devType, m_devInd, m_canInd);
    return true;
}
