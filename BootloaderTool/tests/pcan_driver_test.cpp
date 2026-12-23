/**
 * @file    pcan_driver_test.cpp
 * @brief   PcanDriver / FirmwarePackage / Crc32 行为验证（Qt 控制台）
 * @note    用可控 mock dll 验证帧转换与错误路径，用真实系统 dll 验证加载与符号解析。
 */
#include <QCoreApplication>
#include <QLibrary>
#include <QFile>
#include <QDir>
#include <QString>
#include <stdio.h>
#include "PcanDriver.h"
#include "FirmwarePackage.h"
#include "Crc32.h"
#include "ProtoDefs.h"

static int g_pass = 0, g_fail = 0;
#define CHK(name, cond) do { if (cond) { g_pass++; } else { \
    g_fail++; printf("FAIL: %s (line %d)\n", name, __LINE__); } } while (0)

typedef void   (*PfnReset)(void);
typedef void   (*PfnSetSt)(TPCANStatus);
typedef void   (*PfnPushRx)(DWORD, BYTE, BYTE, const BYTE *);
typedef void   (*PfnGetLastTx)(TPCANMsg *);

static QLibrary *g_mock = 0;
static PfnReset     mockReset = 0;
static PfnSetSt     mockSetInit = 0, mockSetWrite = 0;
static PfnPushRx    mockPush = 0;
static PfnGetLastTx mockLastTx = 0;

static void put16(quint8 *p, quint16 v) { p[0]=(quint8)v; p[1]=(quint8)(v>>8); }
static void put32(quint8 *p, quint32 v)
{ p[0]=(quint8)v; p[1]=(quint8)(v>>8); p[2]=(quint8)(v>>16); p[3]=(quint8)(v>>24); }

/** 构造一个合法的「36B 头 + 96B 固件」包，用于验证头偏移解析 */
static bool makePackage(const QString &path, quint32 *crcOut)
{
    quint8 head[BL_IMAGE_HEAD_SIZE];
    QByteArray fw(96, (char)0xA5);
    quint32 crc;
    quint16 hcrc;
    memset(head, 0, sizeof(head));
    put32(head, BL_IMAGE_MAGIC);
    put16(head + 4, BL_IMAGE_HEAD_SIZE);
    put32(head + 8, (quint32)fw.size());
    crc = crc32Calc(reinterpret_cast<const quint8 *>(fw.constData()), (size_t)fw.size());
    put32(head + 12, crc);
    put32(head + 16, BL_APP_START_F407);
    put16(head + 20, 0x0007U);
    head[22] = 3U; head[23] = 1U; head[24] = 1U; head[25] = 2U; head[26] = 0U;
    put32(head + 28, 0x00000021UL);
    put32(head + 32, 1UL);
    head[6] = 0U; head[7] = 0U;
    hcrc = crc16Calc(head, sizeof(head));
    put16(head + 6, hcrc);

    QFile f(path);
    if (!f.open(QIODevice::WriteOnly)) { return false; }
    f.write(reinterpret_cast<const char *>(head), (qint64)sizeof(head));
    f.write(fw);
    f.close();
    if (crcOut) { *crcOut = crc; }
    return true;
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QString err;
    QString mockPath = QDir(QCoreApplication::applicationDirPath())
                          .absoluteFilePath(QString("../pcan_mock.dll"));
    QString sysPath  = QString("C:/Windows/System32/PCANBasic.dll");

    CHK("CRC self test", crcSelfTest());
    CHK("ProtoDefs ID", BL_ID_PC2DEV(3) == 0x0A2U && BL_ID_DEV2PC(3) == 0x0AAU &&
                         BL_ID_DATA(3) == 0x0B2U && BL_BLOCK_SIZE == 48U);

    /* ---- 1. 加载可控 mock dll ---- */
    PcanDriver d;
    CHK("load mock", d.load(mockPath, &err));
    CHK("isLoaded", d.isLoaded());
    CHK("not open yet", !d.isOpen());

    g_mock = new QLibrary(mockPath);
    CHK("mock lib load", g_mock->load());
    mockReset   = reinterpret_cast<PfnReset>(g_mock->resolve("Mock_Reset"));
    mockSetInit = reinterpret_cast<PfnSetSt>(g_mock->resolve("Mock_SetInitResult"));
    mockSetWrite= reinterpret_cast<PfnSetSt>(g_mock->resolve("Mock_SetWriteResult"));
    mockPush    = reinterpret_cast<PfnPushRx>(g_mock->resolve("Mock_PushRx"));
    mockLastTx  = reinterpret_cast<PfnGetLastTx>(g_mock->resolve("Mock_GetLastTx"));
    CHK("mock exports", mockReset && mockSetInit && mockSetWrite && mockPush && mockLastTx);
    if (!(mockReset && mockSetInit && mockSetWrite && mockPush && mockLastTx)) {
        printf("ABORT: mock exports missing (%s)\n", g_mock->errorString().toUtf8().constData());
        return 1;
    }
    mockReset();

    /* ---- 2. 通道扫描 ---- */
    QVector<PcanDriver::ChannelInfo> list = d.scan();
    CHK("scan 8 channels", list.size() == 8);
    CHK("scan first label", list[0].label == QString("PCAN_USBBUS1"));
    CHK("scan last label",  list[7].label == QString("PCAN_USBBUS8"));
    CHK("scan handles", (int)list[0].handle == 0x51 && (int)list[7].handle == 0x58);
    CHK("scan available", list[0].available && list[7].available);
    CHK("scan device number", list[0].deviceNumber == 0x1234U);

    /* ---- 3. 打开与写帧 ---- */
    CHK("open", d.open(PCAN_USBBUS1, PCAN_BAUD_250K, &err));
    CHK("handle", d.handle() == PCAN_USBBUS1);

    PcanDriver::Frame f;
    f.id = BL_ID_BROADCAST; f.dlc = 8U;
    f.data[0] = BL_CMD_TERMINATE;
    memcpy(&f.data[1], BL_MAGIC_STR, BL_MAGIC_LEN);
    f.data[7] = 0x5AU;
    CHK("write ok", d.write(f, &err));
    CHK("tx count", d.txCount() == 1U);
    {
        TPCANMsg m;
        mockLastTx(&m);
        CHK("tx ID", m.ID == 0x09FU);
        CHK("tx MSGTYPE", m.MSGTYPE == PCAN_MESSAGE_STANDARD);
        CHK("tx LEN", m.LEN == 8);
        CHK("tx magic", m.DATA[0] == 0x01U && memcmp(&m.DATA[1], "@VKEEN", 6) == 0);
        CHK("tx token8", m.DATA[7] == 0x5AU);
    }

    /* ---- 4. 读帧与时间戳转换 ---- */
    {
        quint8 rx[8] = { 0x88U, 0x00U, 0x00U, 0x01U, 0x00U, 0x00U, 0x00U, 0x00U };
        mockPush(0x0AAU, PCAN_MESSAGE_STANDARD, 8, rx);
        PcanDriver::Frame out;
        CHK("read ok", d.read(&out, &err));
        CHK("read ID", out.id == 0x0AAU);
        CHK("read DLC", out.dlc == 8U);
        CHK("read data", out.data[0] == 0x88U && out.data[3] == 0x01U);
        CHK("read ts", out.tsUs == 1000250ULL);
        CHK("rx count", d.rxCount() == 1U);
        CHK("read empty", !d.read(&out, &err));
        CHK("empty no error", err.isEmpty());
    }

    /* ---- 5. 事件句柄与错误路径 ---- */
    CHK("receive event", d.receiveEvent() != 0);
    CHK("reset", d.reset(&err));
    {
        PcanDriver::Frame bad = f;
        bad.dlc = 0U;
        CHK("reject dlc 0", !d.write(bad, &err) && !err.isEmpty());
        bad.dlc = 9U;
        CHK("reject dlc 9", !d.write(bad, &err));
    }
    mockSetWrite(PCAN_ERROR_XMTFULL);
    CHK("write fail path", !d.write(f, &err) && err.contains(QString("MOCK ERROR TEXT")));
    mockSetWrite(PCAN_ERROR_OK);
    CHK("error count", d.errorCount() >= 3U);

    /* ---- 6. 关闭 / 卸载 ---- */
    d.close();
    CHK("closed", !d.isOpen());
    CHK("write after close", !d.write(f, &err));
    CHK("last error text", !d.lastErrorText().isEmpty());
    d.unload();
    CHK("unloaded", !d.isLoaded());

    /* ---- 7. 初始化失败路径 ---- */
    CHK("reload mock", d.load(mockPath, &err));
    mockSetInit(PCAN_ERROR_ILLHW);
    CHK("open fail", !d.open(PCAN_USBBUS2, PCAN_BAUD_250K, &err));
    CHK("open fail text", err.contains(QString("MOCK ERROR TEXT")));
    mockSetInit(PCAN_ERROR_OK);
    d.unload();

    /* ---- 8. 真实系统 dll：加载 + 9 符号 + 扫描 ---- */
    PcanDriver real;
    CHK("real dll load", real.load(sysPath, &err));
    CHK("real isLoaded", real.isLoaded());
    {
        QVector<PcanDriver::ChannelInfo> rl = real.scan();
        CHK("real scan 8", rl.size() == 8);
        CHK("real scan labels", rl[0].label == QString("PCAN_USBBUS1"));
        bool opened = real.open(PCAN_USBBUS1, PCAN_BAUD_250K, &err);
        if (!opened) {
            CHK("real open error text", !err.isEmpty());
        }
        printf("INFO: real CAN_Initialize(%s) -> %s\n",
               opened ? "OK" : "FAIL", err.toUtf8().constData());
        real.close();
        real.unload();
    }

    /* ---- 9. 固件包头偏移解析 ---- */
    {
        quint32 crc = 0U;
        QString pkg = QDir(QCoreApplication::applicationDirPath())
                        .absoluteFilePath(QString("_pkg_test.bin"));
        PackageInfo info;
        FirmwarePackage fp;
        CHK("make package", makePackage(pkg, &crc));
        CHK("package load", fp.load(pkg, &info));
        CHK("pkg valid", info.valid);
        CHK("pkg nodeId", info.nodeId == 3U);
        CHK("pkg devType", info.devType == 0x0007U);
        CHK("pkg loadAddr", info.loadAddr == BL_APP_START_F407);
        CHK("pkg version (two fields)", info.version == QString("1.2"));
        CHK("pkg fwSize", info.fwSize == 96U);
        CHK("pkg crc32", info.fwCrc32 == crc);
        CHK("pkg firmware", fp.firmware().size() == 96);
        QFile::remove(pkg);
    }

    delete g_mock;
    printf("\n==== PASS=%d FAIL=%d ====\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
