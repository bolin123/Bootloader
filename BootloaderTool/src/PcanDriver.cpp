/**
 * @file    PcanDriver.cpp
 * @brief   PCANBasic.dll 动态加载与通道/收发封装（P1 实现）
 * @note    所有 CAN_* API 只在 worker 线程内调用；本类不持 Q_OBJECT、不发信号。
 */
#include <string.h>
#include <QLibrary>
#include "PcanDriver.h"

static_assert(sizeof(TPCANMsg) == 16, "TPCANMsg layout mismatch with PCANBasic.h");

PcanDriver::ChannelInfo::ChannelInfo()
    : handle(PCAN_NONEBUS), deviceNumber(0U), label(), available(false),
      lastStatus(PCAN_ERROR_OK)
{
}

PcanDriver::PcanDriver()
    : m_lib(0),
      m_pfnInit(0), m_pfnUninit(0), m_pfnReset(0), m_pfnGetStatus(0),
      m_pfnRead(0), m_pfnWrite(0), m_pfnGetValue(0), m_pfnSetValue(0),
      m_pfnGetErrorText(0),
      m_handle(PCAN_NONEBUS), m_baud(PCAN_BAUD_250K), m_open(false),
      m_lastErrorText(), m_rxCount(0U), m_txCount(0U), m_errorCount(0U)
{
}

PcanDriver::~PcanDriver()
{
    unload();
}

/* ========================================================================== */
/* ICanDriver 适配层：把原有 PCAN 特定 API 映射到统一接口                       */
/* ========================================================================== */
QString PcanDriver::deviceName() const
{
    return QString("PCAN");
}

QString PcanDriver::defaultDll() const
{
    return QString("PCANBasic.dll");
}

QVector<CanChannelInfo> PcanDriver::scanChannels()
{
    QVector<ChannelInfo> src = scan();
    QVector<CanChannelInfo> out;
    int i;
    for (i = 0; i < src.size(); i++) {
        CanChannelInfo c;
        c.handle    = (quint32)src[i].handle;
        c.label     = src[i].label;
        c.available = src[i].available;
        out.append(c);
    }
    return out;
}

bool PcanDriver::openChannel(quint32 handle, QString *err)
{
    return open((TPCANHandle)handle, PCAN_BAUD_250K, err);
}

void PcanDriver::clearError(QString *err)
{
    if (err != 0) {
        err->clear();
    }
}

void PcanDriver::setError(QString *err, const QString &text)
{
    m_lastErrorText = text;
    m_errorCount++;
    if (err != 0) {
        *err = text;
    }
}

QString PcanDriver::statusText(TPCANStatus st)
{
    char buf[256];
    if (m_pfnGetErrorText == 0) {
        return QString("PCAN error ") + QString::number((int)st);
    }
    memset(buf, 0, sizeof(buf));
    if (m_pfnGetErrorText(st, PCAN_LANGUAGE_NEUTRAL, buf) != PCAN_ERROR_OK) {
        return QString("PCAN error ") + QString::number((int)st);
    }
    return QString(buf);
}

bool PcanDriver::resolveAll(QString *err)
{
    m_pfnInit          = reinterpret_cast<PfnInitialize>(m_lib->resolve("CAN_Initialize"));
    m_pfnUninit        = reinterpret_cast<PfnUninitialize>(m_lib->resolve("CAN_Uninitialize"));
    m_pfnReset         = reinterpret_cast<PfnReset>(m_lib->resolve("CAN_Reset"));
    m_pfnGetStatus     = reinterpret_cast<PfnGetStatus>(m_lib->resolve("CAN_GetStatus"));
    m_pfnRead          = reinterpret_cast<PfnRead>(m_lib->resolve("CAN_Read"));
    m_pfnWrite         = reinterpret_cast<PfnWrite>(m_lib->resolve("CAN_Write"));
    m_pfnGetValue      = reinterpret_cast<PfnGetValue>(m_lib->resolve("CAN_GetValue"));
    m_pfnSetValue      = reinterpret_cast<PfnSetValue>(m_lib->resolve("CAN_SetValue"));
    m_pfnGetErrorText  = reinterpret_cast<PfnGetErrorText>(m_lib->resolve("CAN_GetErrorText"));

    if ((m_pfnInit == 0) || (m_pfnUninit == 0) || (m_pfnReset == 0) ||
        (m_pfnGetStatus == 0) || (m_pfnRead == 0) || (m_pfnWrite == 0) ||
        (m_pfnGetValue == 0) || (m_pfnSetValue == 0) || (m_pfnGetErrorText == 0)) {
        setError(err, QString("PCANBasic.dll 缺少必需的导出符号"));
        return false;
    }
    return true;
}

bool PcanDriver::load(const QString &dllPath, QString *err)
{
    clearError(err);
    unload();

    m_lib = new QLibrary(dllPath);
    if (!m_lib->load()) {
        setError(err, QString("加载 PCANBasic.dll 失败: ") + m_lib->errorString());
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

void PcanDriver::unload()
{
    close();
    if (m_lib != 0) {
        if (m_lib->isLoaded()) {
            m_lib->unload();
        }
        delete m_lib;
        m_lib = 0;
    }
    m_pfnInit = 0; m_pfnUninit = 0; m_pfnReset = 0; m_pfnGetStatus = 0;
    m_pfnRead = 0; m_pfnWrite = 0; m_pfnGetValue = 0; m_pfnSetValue = 0;
    m_pfnGetErrorText = 0;
}

bool PcanDriver::isLoaded() const
{
    return (m_lib != 0) && (m_lib->isLoaded()) && (m_pfnInit != 0);
}

bool PcanDriver::isOpen() const      { return m_open; }
TPCANHandle PcanDriver::handle() const { return m_handle; }
QString PcanDriver::lastErrorText() const { return m_lastErrorText; }
quint32 PcanDriver::rxCount() const { return m_rxCount; }
quint32 PcanDriver::txCount() const { return m_txCount; }
quint32 PcanDriver::errorCount() const { return m_errorCount; }

QVector<PcanDriver::ChannelInfo> PcanDriver::scan()
{
    QVector<ChannelInfo> list;
    TPCANHandle h;
    if (!isLoaded()) {
        return list;
    }
    for (h = PCAN_USB_HANDLE_FIRST; h <= PCAN_USB_HANDLE_LAST; h++) {
        ChannelInfo info;
        TPCANStatus st;
        info.handle = h;
        info.label = QString("PCAN_USBBUS") + QString::number((int)(h - PCAN_USBBUS1 + 1U));

        /* 试初始化后立刻释放，不改变总线状态、不占用通道 */
        st = m_pfnInit(h, PCAN_BAUD_250K, 0, 0, 0);
        info.lastStatus = st;
        if (st == PCAN_ERROR_OK) {
            info.available = true;
            DWORD dn = 0U;
            if (m_pfnGetValue(h, PCAN_DEVICE_NUMBER, &dn, (DWORD)sizeof(dn)) == PCAN_ERROR_OK) {
                info.deviceNumber = (quint32)dn;
            }
            (void)m_pfnUninit(h);
        } else {
            m_lastErrorText = statusText(st);
        }
        list.append(info);
    }
    return list;
}

bool PcanDriver::open(TPCANHandle ch, TPCANBaudrate baud, QString *err)
{
    TPCANStatus st;
    clearError(err);
    if (!isLoaded()) {
        setError(err, QString("PCANBasic.dll 未加载"));
        return false;
    }
    close();
    st = m_pfnInit(ch, baud, 0, 0, 0);
    if (st != PCAN_ERROR_OK) {
        setError(err, QString("CAN_Initialize 失败: ") + statusText(st));
        return false;
    }
    m_handle = ch;
    m_baud   = baud;
    m_open   = true;
    return true;
}

void PcanDriver::close()
{
    if (m_open && (m_pfnUninit != 0)) {
        (void)m_pfnUninit(m_handle);
    }
    m_open   = false;
    m_handle = PCAN_NONEBUS;
}

bool PcanDriver::write(const Frame &f, QString *err)
{
    TPCANMsg msg;
    TPCANStatus st;
    clearError(err);
    if (!m_open) {
        setError(err, QString("CAN 通道未打开"));
        return false;
    }
    if ((f.dlc == 0U) || (f.dlc > 8U)) {
        setError(err, QString("DLC 非法: ") + QString::number((int)f.dlc));
        return false;
    }
    memset(&msg, 0, sizeof(msg));
    msg.ID      = (DWORD)f.id;
    msg.MSGTYPE = (TPCANMessageType)((f.flags == 0U) ? PCAN_MESSAGE_STANDARD : f.flags);
    msg.LEN     = (BYTE)f.dlc;
    memcpy(msg.DATA, f.data, f.dlc);
    st = m_pfnWrite(m_handle, &msg);
    if (st != PCAN_ERROR_OK) {
        setError(err, QString("CAN_Write 失败: ") + statusText(st));
        return false;
    }
    m_txCount++;
    return true;
}

bool PcanDriver::read(Frame *out, QString *err)
{
    TPCANMsg msg;
    TPCANTimestamp ts;
    TPCANStatus st;
    clearError(err);
    if (!m_open) {
        setError(err, QString("CAN 通道未打开"));
        return false;
    }
    if (out == 0) {
        setError(err, QString("输出缓冲区为空"));
        return false;
    }
    memset(&msg, 0, sizeof(msg));
    memset(&ts, 0, sizeof(ts));
    st = m_pfnRead(m_handle, &msg, &ts);
    if (st == PCAN_ERROR_QRCVEMPTY) {
        return false;   /* err 保持空 = 队列空，不是错误 */
    }
    if (st != PCAN_ERROR_OK) {
        setError(err, QString("CAN_Read 失败: ") + statusText(st));
        return false;
    }
    out->id    = (quint32)msg.ID;
    out->dlc   = (quint8)msg.LEN;
    out->flags = (quint8)msg.MSGTYPE;
    memset(out->data, 0, sizeof(out->data));
    memcpy(out->data, msg.DATA, (msg.LEN > 8U) ? 8U : msg.LEN);
    out->tsUs  = (quint64)ts.millis * 1000ULL + (quint64)ts.micros;
    m_rxCount++;
    return true;
}

bool PcanDriver::reset(QString *err)
{
    TPCANStatus st;
    clearError(err);
    if (!m_open) {
        setError(err, QString("CAN 通道未打开"));
        return false;
    }
    st = m_pfnReset(m_handle);
    if (st != PCAN_ERROR_OK) {
        setError(err, QString("CAN_Reset 失败: ") + statusText(st));
        return false;
    }
    return true;
}

void *PcanDriver::receiveEvent() const
{
    HANDLE h = 0;
    TPCANStatus st;
    if (!m_open || (m_pfnGetValue == 0)) {
        return 0;
    }
    st = m_pfnGetValue(m_handle, PCAN_RECEIVE_EVENT, &h, (DWORD)sizeof(h));
    if (st != PCAN_ERROR_OK) {
        return 0;
    }
    return (void *)h;
}
