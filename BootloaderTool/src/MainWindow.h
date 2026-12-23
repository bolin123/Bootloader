/**
 * @file    MainWindow.h
 * @brief   主界面（单页四区 + 诊断 Tab，方案 v1.0 §3.1/§3.2）
 * @note    UI 线程只做展示与命令投递；协议与定时全部在 CanWorker 线程。
 */
#ifndef MAIN_WINDOW_H
#define MAIN_WINDOW_H

#include <QMainWindow>
#include <QList>
#include "UpgradeController.h"

class QComboBox;
class QPushButton;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QTabWidget;
class QTableWidget;
class QGroupBox;
class QProgressBar;
class QCheckBox;
class CanWorker;
class DiagWidget;
class LogModel;
class FirmwarePackage;

class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = 0);
    ~MainWindow();

private slots:
    void onDriverReady(bool ok, const QString &msg);
    void onScanDone(const QStringList &labels, const QList<int> &handles,
                    const QList<bool> &available);
    void onChannelOpened(bool ok, const QString &msg);
    void onFrame(quint32 id, quint8 dlc, const QByteArray &data, quint64 tsUs);
    void onBusStats(quint32 rx, quint32 tx, quint32 errors);
    void onError(const QString &msg);

    void onStateChanged(int state, const QString &hint);
    void onLogLine(int level, const QString &text);
    void onCsvRow(const QString &row);
    void onDeviceList(const QList<DeviceRow> &devices);
    void onDeviceInfo(quint8 nodeId, quint16 devType, quint8 hwVer,
                       int maj, int min, quint32 size, quint32 crc);
    void onPackageInfo(const QString &kv);
    void onProgress(int done, int total, double rate, int retries, int eta);
    void onDetailText(const QString &text);
    void onSessionInfo(quint32 token, quint8 nodeId, const QString &channel);
    void onHandshakeCountdown(int remainSec);
    void onRequestRebootConfirm(quint32 recvSize);
    void onResultCode(quint8 code, const QString &text);
    void onHeartbeatInfo(int activeCh, bool consistent);
    void onSessionSummary(const QString &text);

    void onDeviceChanged(int index);
    void onConnectClicked();
    void onScanClicked();
    void onBrowseClicked();
    void onRefreshClicked();
    void onQueryInfoClicked();
    void onDiagClicked();
    void onStartClicked();
    void onAbortClicked();
    void onRehandshakeClicked();
    void onExportClicked();
    void onClearLogClicked();
    void onRawFrameToggled(bool on);
    void onDiagCaptureChanged(bool on);
    void onResetBusRequested();
    void onDeviceSelected();
    void onLogLineAdded(const QString &line);

private:
    void buildUi();
    void applyState(int state);
    void refreshButtons();
    void updatePackageCheck();
    void setSteps(int active, bool error);
    void setHint(const QString &text, int level);
    void logLocal(int level, const QString &text);
    void autoSaveLog(const QString &summary);
    void post(int type, quint32 u32 = 0U, const QString &text = QString());
    static QString kvValue(const QString &kv, const QString &key);

    /* 连接栏 */
    QComboBox      *cbDevice;   /* PCAN / CANalyst-2 */
    QComboBox      *cbChannel;
    QPushButton    *btnScan;
    QPushButton    *btnConnect;
    QLabel         *lblBaud;
    QLabel         *lblCanState;
    /* 固件包 */
    QLineEdit      *edtPkgPath;
    QPushButton    *btnBrowse;
    QGroupBox      *grpPkgInfo;
    QLabel         *lblNodeId, *lblDevType, *lblVer;
    QLabel         *lblFwSize, *lblCrc32, *lblLoadAddr;
    QLabel         *lblPkgCheck;
    /* 设备列表 */
    QTableWidget   *tblDevices;
    QPushButton    *btnRefresh;
    QPushButton    *btnQueryInfo;
    QPushButton    *btnDiag;
    /* 流程 / 指标 */
    QList<QLabel *> m_steps;
    QLabel         *lblHint;
    QProgressBar   *progressBar;
    QLabel         *lblMetricBlocks, *lblMetricRate;
    QLabel         *lblMetricRetry, *lblMetricEta;
    QLabel         *lblDetail;
    QLabel         *lblToken;
    /* 日志 / 按钮 */
    QPlainTextEdit *txtLog;
    QPushButton    *btnStart, *btnAbort, *btnRehandshake;
    QCheckBox      *chkRawFrame;
    QPushButton    *btnExportLog;
    QPushButton    *btnClearLog;
    QTabWidget     *tabs;
    DiagWidget     *diag;

    CanWorker      *m_worker;
    UpgradeController *m_ctrl;
    LogModel       *m_log;
    FirmwarePackage *m_pkgUi;
    PackageInfo     m_pkgInfoUi;

    QList<int>      m_handles;
    QList<DeviceRow> m_devices;
    bool            m_connected;
    int             m_state;
    bool            m_pkgCheckOk;
    bool            m_rollbackWarn;   /* 目标版本低于当前版本：v1.5 允许升级，仅作文字提示 */
    int             m_selectedNodeId;
    bool            m_curVerKnown;
    int             m_curMaj, m_curMin;
    int             m_countdown;
    int             m_hbCount;
    quint32         m_token;
    quint8          m_nodeId;
    QString         m_channelLabel;
    QString         m_lastSummary;
};

#endif /* MAIN_WINDOW_H */
